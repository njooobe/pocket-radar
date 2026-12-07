#include "pr/data_list.h"

#include "pr/aircraft_info.h"
#include "pr/basemap.h"
#include "pr/relief.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace pr {

namespace {

// One line at a time: `at` moves past it. False at the end of the text.
bool nextLine(const char* text, size_t len, size_t& at, const char*& line, size_t& lineLen) {
    if (at >= len) return false;
    line = text + at;
    size_t n = 0;
    while (at + n < len && text[at + n] != '\n') ++n;
    at += n + (at + n < len ? 1 : 0);
    while (n > 0 && (line[n - 1] == '\r' || line[n - 1] == ' ' || line[n - 1] == '\t')) --n;
    lineLen = n;
    return true;
}

// The next word of a line, copied into `out` (cut short it does not count).
bool word(const char*& p, const char* end, char* out, size_t cap) {
    while (p < end && (*p == ' ' || *p == '\t')) ++p;
    const char* start = p;
    while (p < end && *p != ' ' && *p != '\t') ++p;
    const size_t n = size_t(p - start);
    if (n == 0 || n >= cap) return false;
    std::memcpy(out, start, n);
    out[n] = 0;
    return true;
}

bool number(const char* s, int base, uint32_t& out) {
    if (!s[0]) return false;
    char* end = nullptr;
    const unsigned long long v = std::strtoull(s, &end, base);
    if (*end || v > 0xFFFFFFFFull) return false;
    out = uint32_t(v);
    return true;
}

bool checksum(const char* s, uint32_t& out) {
    return std::strlen(s) == 8 && number(s, 16, out);
}

}  // namespace

const DataFileInfo& dataFileInfo(DataFile file) {
    static const DataFileInfo kFiles[] = {
        {"basemap.prmap", kMapFormatVersion},
        {"aircraft.prair", kAircraftFormatVersion},
        {"relief.prrel", kReliefFormatVersion},
    };
    static_assert(sizeof kFiles / sizeof kFiles[0] == size_t(DataFile::Count), "one for each file");
    return kFiles[size_t(file) < size_t(DataFile::Count) ? size_t(file) : 0];
}

int parseDataList(const char* text, size_t len, DataEntry* out, int cap) {
    size_t at = 0;
    const char* line;
    size_t n;
    if (!nextLine(text, len, at, line, n)) return -1;
    {
        char title[24], version[8];
        const char* p = line;
        uint32_t v;
        if (!word(p, line + n, title, sizeof title) || std::strcmp(title, "pocket-radar-data") != 0) return -1;
        if (!word(p, line + n, version, sizeof version) || !number(version, 10, v) || v != uint32_t(kDataListVersion)) return -1;
    }
    int count = 0;
    while (count < cap && nextLine(text, len, at, line, n)) {
        if (n == 0 || line[0] == '#') continue;
        const char* p = line;
        const char* end = line + n;
        DataEntry e;
        char format[8], size[12], crc[12];
        uint32_t f;
        if (!word(p, end, e.name, sizeof e.name) || !proto::plainFileName(e.name)) continue;
        if (!word(p, end, format, sizeof format) || !number(format, 10, f) || f > 0xFFFF) continue;
        if (!word(p, end, size, sizeof size) || !number(size, 10, e.size) || e.size == 0) continue;
        if (!word(p, end, crc, sizeof crc) || !checksum(crc, e.crc)) continue;
        if (!word(p, end, e.url, sizeof e.url)) continue;
        if (std::strncmp(e.url, "https://", 8) != 0 && std::strncmp(e.url, "http://", 7) != 0) continue;
        e.format = uint16_t(f);
        out[count++] = e;
    }
    return count;
}

const DataEntry* pickData(const DataEntry* list, int count, const char* name, uint16_t format) {
    const DataEntry* found = nullptr;
    for (int i = 0; i < count; ++i) {
        if (std::strcmp(list[i].name, name) == 0 && list[i].format == format) found = &list[i];
    }
    return found;
}

int parseDataRecords(const char* text, size_t len, DataRecord* out, int cap) {
    size_t at = 0;
    const char* line;
    size_t n;
    int count = 0;
    while (count < cap && nextLine(text, len, at, line, n)) {
        const char* p = line;
        const char* end = line + n;
        DataRecord r;
        char size[12], crc[12];
        if (!word(p, end, r.name, sizeof r.name) || !proto::plainFileName(r.name)) continue;
        if (!word(p, end, size, sizeof size) || !number(size, 10, r.size)) continue;
        if (!word(p, end, crc, sizeof crc) || !checksum(crc, r.crc)) continue;
        out[count++] = r;
    }
    return count;
}

size_t formatDataRecords(const DataRecord* records, int count, char* out, size_t cap) {
    size_t n = 0;
    for (int i = 0; i < count; ++i) {
        const int w = std::snprintf(out + n, cap - n, "%s %u %08x\n", records[i].name, unsigned(records[i].size),
                                    unsigned(records[i].crc));
        if (w < 0 || size_t(w) >= cap - n) return 0;
        n += size_t(w);
    }
    if (n >= cap) return 0;
    out[n] = 0;
    return n;
}

int rememberData(DataRecord* records, int count, int cap, const char* name, uint32_t size, uint32_t crc) {
    int at = -1;
    for (int i = 0; i < count; ++i) {
        if (std::strcmp(records[i].name, name) == 0) at = i;
    }
    if (at < 0) {
        if (count >= cap) {  // the oldest gives way
            std::memmove(records, records + 1, sizeof(DataRecord) * size_t(cap - 1));
            count = cap - 1;
        }
        at = count++;
    }
    DataRecord& r = records[at];
    r = DataRecord();
    std::snprintf(r.name, sizeof r.name, "%s", name);
    r.size = size;
    r.crc = crc;
    return count;
}

int forgetData(DataRecord* records, int count, const char* name) {
    int kept = 0;
    for (int i = 0; i < count; ++i) {
        if (std::strcmp(records[i].name, name) == 0) continue;
        if (kept != i) records[kept] = records[i];
        ++kept;
    }
    return kept;
}

bool recordedCrc(const DataRecord* records, int count, const char* name, uint32_t size, uint32_t& crc) {
    for (int i = 0; i < count; ++i) {
        const DataRecord& r = records[i];
        // A record of another size is of a file that is no longer there.
        if (std::strcmp(r.name, name) == 0 && r.size == size) {
            crc = r.crc;
            return true;
        }
    }
    return false;
}

bool dataIsCurrent(const DataEntry& entry, int64_t sizeOnCard, const DataRecord* records, int count) {
    if (sizeOnCard < 0 || uint64_t(sizeOnCard) != entry.size) return false;
    uint32_t crc;
    return !recordedCrc(records, count, entry.name, entry.size, crc) || crc == entry.crc;
}

}  // namespace pr
