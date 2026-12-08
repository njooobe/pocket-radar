// What lives on the SD card, all in one folder:
//
//   pocket-radar/basemap.prmap   a map with more detail than the one in flash
//   pocket-radar/log.txt         the warnings, kept across restarts
//   pocket-radar/data.txt        the files the device put here, with their checksums
//   pocket-radar/firmware.bin    a new firmware to install (update.cpp)
//
// The device works the same without a card: everything here is optional.
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <memory>
#include <mutex>
#include <new>
#include <sys/stat.h>
#include <unistd.h>

#include "app.h"
#include "board/board.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net/net.h"
#include "pr/data_list.h"

namespace app {

namespace proto = pr::proto;

namespace {

constexpr char TAG[] = "card";
constexpr long kLogMaxBytes = 256 * 1024;   // then log.txt becomes log.old
constexpr uint32_t kLogEveryMs = 15000;

pr::FileMapSource* s_map = nullptr;
// The relief: a view needs a few tiles of a few kilobytes each, and the
// interface keeps the picture it made of them, so little is remembered here.
constexpr char kReliefName[] = "relief.prrel";
constexpr uint32_t kReliefCacheBytes = 256 * 1024;
pr::FileMapSource* s_relief = nullptr;
// The files in use, let go: the card is going away, or one of its files is
// being replaced or removed and may be one of these.
void closeFiles() {
    if (s_map) s_map->close();
    if (s_relief) s_relief->close();
}
// The aircraft tables, whole, in the external memory; and whether the card
// may hold others than those (a card that came, a file that changed).
constexpr char kAircraftName[] = "aircraft.prair";
constexpr long kAircraftMaxBytes = 2 * 1024 * 1024;  // eight times what they are today
uint8_t* s_aircraft = nullptr;
std::atomic<uint32_t> s_aircraftSize{0};
std::atomic<bool> s_aircraftStale{true};
// The file arriving from the computer (cardFetch), touched only with the card
// held: if the card is unmounted meanwhile, the hook closes it first, so that
// nothing is left open on a card that is going away.
FILE* s_fetchFile = nullptr;

void path(char* out, size_t cap, const char* name) {
    snprintf(out, cap, "%s/%s%s%s", board::kSdRoot, kCardFolder, name[0] ? "/" : "", name);
}

// What data.txt says, read from the card when first needed. The card that
// comes back after an unmount may be another one: read again then.
std::atomic<bool> s_recordsLoaded{false};

// Called by the board just before the card is unmounted, with the card held.
void beforeUnmount() {
    s_recordsLoaded = false;
    s_aircraftStale = true;  // the card that comes back may be another one
    closeFiles();
    if (s_fetchFile) {
        fclose(s_fetchFile);
        s_fetchFile = nullptr;
    }
    cardFilesUnmounting();
}

// Files left half written by a transfer that never ended (the device was
// switched off, or the card ejected halfway): nobody will finish them.
void removeLeftovers() {
    char dir[64];
    path(dir, sizeof dir, "");
    if (!board::sdUse()) return;
    if (DIR* d = opendir(dir)) {
        char doomed[4][96];  // whole paths
        const size_t dirLen = strlen(dir);
        int n = 0;
        while (dirent* e = readdir(d)) {
            const size_t len = strlen(e->d_name);
            if (n < 4 && len > 5 && dirLen + 1 + len < sizeof doomed[0] && !strcmp(e->d_name + len - 5, ".part")) {
                memcpy(doomed[n], dir, dirLen);
                doomed[n][dirLen] = '/';
                memcpy(doomed[n] + dirLen + 1, e->d_name, len + 1);
                ++n;
            }
        }
        closedir(d);
        for (int i = 0; i < n; ++i) {
            if (unlink(doomed[i]) == 0) ESP_LOGI(TAG, "removed %s, left by a transfer that never ended", doomed[i]);
        }
    }
    board::sdDone();
}

// Appends the warnings that arrived since the last time. With the card in use.
void appendLog(uint32_t& cursor, bool& headerDone) {
    char file[64], line[160];
    path(file, sizeof file, "");
    mkdir(file, 0777);  // fails when it is already there: fine
    path(file, sizeof file, "log.txt");
    struct stat info;
    if (stat(file, &info) == 0 && info.st_size > kLogMaxBytes) {
        char old[64];
        path(old, sizeof old, "log.old");
        unlink(old);
        rename(file, old);
    }
    FILE* f = fopen(file, "a");
    if (!f) return;
    if (!headerDone) {
        headerDone = true;
        fprintf(f, "---- start, firmware %s ----\n", version());
    }
    while (journalNext(cursor, line, sizeof line)) fprintf(f, "%s\n", line);
    fclose(f);
}

uint32_t s_logCursor = 0;   // the next journal entry to copy
bool s_logHeaderDone = false;

void logOnce() {
    if (!journalPending(s_logCursor) && s_logHeaderDone) return;
    if (!board::sdUse()) return;  // also what keeps two tasks from writing together
    appendLog(s_logCursor, s_logHeaderDone);
    board::sdDone();
}

void logTask(void*) {
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(kLogEveryMs));
        logOnce();
    }
}

}  // namespace

void cardLogNow() {
    logOnce();
}

void cardInit() {
    board::sdOnUnmount(beforeUnmount);
    board::sdMount();
    cardSweep();
    xTaskCreate(logTask, "cardlog", 4096, nullptr, 1, nullptr);
}

void cardSweep() {
    removeLeftovers();
}

pr::MapSource* cardMapOpen() {
    if (board::sdInfo().state != board::SdState::Mounted) return nullptr;
    if (!s_map) s_map = new pr::FileMapSource();
    char file[64];
    path(file, sizeof file, "basemap.prmap");
    return s_map->open(file) ? s_map : nullptr;
}

bool cardMapFailed() {
    return s_map && s_map->failed();
}

pr::MapSource* cardReliefOpen() {
    if (board::sdInfo().state != board::SdState::Mounted) return nullptr;
    if (!s_relief) s_relief = new pr::FileMapSource(kReliefCacheBytes, 0);
    char file[64];
    path(file, sizeof file, kReliefName);
    return s_relief->open(file) ? s_relief : nullptr;
}

bool cardReliefFailed() {
    return s_relief && s_relief->failed();
}

void cardAircraftLook(pr::AircraftInfo& info) {
    if (!s_aircraftStale) return;
    if (!board::sdUse()) return;  // no card: what was read stays, until one comes
    s_aircraftStale = false;
    info.close();
    heap_caps_free(s_aircraft);
    s_aircraft = nullptr;
    s_aircraftSize = 0;
    char file[64];
    path(file, sizeof file, kAircraftName);
    struct stat sb;
    const bool there = stat(file, &sb) == 0;
    size_t size = 0;
    if (there && sb.st_size > 0 && sb.st_size <= kAircraftMaxBytes) {
        size = size_t(sb.st_size);
        s_aircraft = static_cast<uint8_t*>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM));
        FILE* f = s_aircraft ? fopen(file, "rb") : nullptr;
        const bool whole = f && fread(s_aircraft, 1, size, f) == size;
        if (f) fclose(f);
        if (!whole) {
            heap_caps_free(s_aircraft);
            s_aircraft = nullptr;
        }
    }
    board::sdDone();
    if (s_aircraft && info.open(s_aircraft, size)) {
        s_aircraftSize = uint32_t(size);
        ESP_LOGI(TAG, "aircraft tables from the card: %u KB", unsigned(size / 1024));
    } else if (there) {
        ESP_LOGW(TAG, "%s/%s on the card %s", kCardFolder, kAircraftName,
                 s_aircraft ? "is not a file of aircraft tables this firmware reads" : "could not be read");
        heap_caps_free(s_aircraft);
        s_aircraft = nullptr;
    }
}

uint32_t cardAircraftBytes() {
    return s_aircraftSize;
}

bool cardSwapIn(const char* part, const char* file) {
    // The map in use may be the very file being replaced. The state is held,
    // so the interface (which draws under it) waits while the old file is let
    // go; and the card is held, so that it cannot be unmounted halfway.
    std::lock_guard<std::mutex> lock(state().mutex);
    if (!board::sdUse()) return false;
    closeFiles();
    unlink(file);
    const bool ok = rename(part, file) == 0;
    board::sdDone();
    s_aircraftStale = true;  // the new file may be the tables
    askCard(CardRequest::Look);  // a new map, a new firmware: the task that draws takes them
    return ok;
}

void askCard(CardRequest request) {
    CardRequest& pending = state().cardRequest;
    if (pending == CardRequest::None || request != CardRequest::Look) pending = request;
}

bool cardRequest(CardRequest request, uint32_t waitMs) {
    {
        std::lock_guard<std::mutex> lock(state().mutex);
        askCard(request);
    }
    for (uint32_t waited = 0; waited < waitMs; waited += 50) {
        vTaskDelay(pdMS_TO_TICKS(50));
        std::lock_guard<std::mutex> lock(state().mutex);
        if (state().cardRequest == CardRequest::None) return true;
    }
    return waitMs == 0;
}

void cardMapStats(uint32_t& sizeBytes, uint32_t& reads, uint32_t& inMemory) {
    sizeBytes = s_map ? s_map->size() : 0;
    reads = s_map ? s_map->fileReads() : 0;
    inMemory = s_map ? s_map->bytesInMemory() : 0;
}

void cardReliefStats(uint32_t& sizeBytes, uint32_t& reads, uint32_t& inMemory) {
    sizeBytes = s_relief ? s_relief->size() : 0;
    reads = s_relief ? s_relief->fileReads() : 0;
    inMemory = s_relief ? s_relief->bytesInMemory() : 0;
}

namespace {

struct FetchJob {
    uint32_t done = 0, total = 0, crc = 0;
    uint32_t lastPrintMs = 0;
    bool writeFailed = false;
    bool console = false;  // asked from the console: progress lines for the computer, messages there
};

// One download at a time, from the console or of the files of the project's
// list (asked from the menu or by the phone). How far it got, for the screen.
std::atomic<bool> s_fetching{false};
std::atomic<uint32_t> s_fetchDone{0}, s_fetchTotal{0};

// Takes the one place for a download: false when another one has it.
bool fetchClaim() {
    bool idle = false;
    if (!s_fetching.compare_exchange_strong(idle, true)) return false;
    s_fetchDone = 0;  // the screen must not show the previous one's progress
    s_fetchTotal = 0;
    return true;
}

// Messages for whoever asked: the console, or the log when it was the menu.
void say(bool console, bool problem, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
void say(bool console, bool problem, const char* fmt, ...) {
    char line[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (console) printf("%s\n", line);
    else if (problem) ESP_LOGW(TAG, "%s", line);
    else ESP_LOGI(TAG, "%s", line);
}

bool fetchSink(void* ctx, const uint8_t* data, size_t len) {
    auto* job = static_cast<FetchJob*>(ctx);
    // The card is held while writing, so that it cannot be unmounted halfway.
    bool written = false;
    if (board::sdUse()) {
        written = s_fetchFile && fwrite(data, 1, len, s_fetchFile) == len;
        board::sdDone();
    }
    if (!written) {  // full, or the card went away (and the file with it)
        job->writeFailed = true;
        return false;
    }
    job->crc = esp_rom_crc32_le(job->crc, data, len);
    job->done += uint32_t(len);
    s_fetchDone = job->done;
    s_fetchTotal = job->total;
    if (job->console && nowMs() - job->lastPrintMs >= 1000) {  // a line a second: the computer shows the progress
        job->lastPrintMs = nowMs();
        printf("#PROGRESS %u\n", unsigned(job->done));
        fflush(stdout);
    }
    return true;
}

// Only plain names inside our folder: no path may lead elsewhere on the card.
bool plainName(const char* name) {
    if (!name[0] || strlen(name) > 40 || name[0] == '.') return false;
    for (const char* c = name; *c; ++c) {
        const bool ok = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '.' ||
                        *c == '-' || *c == '_';
        if (!ok) return false;
    }
    return true;
}

// The download itself, for the console and for the files of the list. How it
// ended is said the way the phone is told of a file (FileStatus): Done, or why not.
proto::FileStatus fetchToCard(const char* url, const char* name, const uint32_t* expectedCrc, bool console) {
    using proto::FileStatus;
    if (!plainName(name)) {
        say(console, true, "bad name: only letters, digits, dot and dash");
        return FileStatus::BadName;
    }
    if (!net::wifiState().connected) {
        say(console, true, "Wi-Fi is not connected: the file comes that way");
        return FileStatus::NoAnswer;
    }
    char file[80], part[88];
    path(file, sizeof file, name);
    snprintf(part, sizeof part, "%s.part", file);

    // The download goes to a file of its own; the real one is replaced only
    // when everything arrived and the checksum matches.
    if (!board::sdUse()) {
        say(console, true, "no card mounted");
        return FileStatus::NoCard;
    }
    char dir[64];
    path(dir, sizeof dir, "");
    mkdir(dir, 0777);
    s_fetchFile = fopen(part, "wb");
    if (s_fetchFile) setvbuf(s_fetchFile, nullptr, _IOFBF, 16 * 1024);
    const bool opened = s_fetchFile != nullptr;
    board::sdDone();
    if (!opened) {
        say(console, true, "cannot write to the card (locked? full?)");
        return FileStatus::WriteError;
    }
    FetchJob job;
    job.console = console;
    const uint32_t t0 = nowMs();
    bool ok = net::download(url, fetchSink, &job, job.total);
    // Closing writes what is left in the buffer. If the card went away
    // meanwhile, the file was closed with it.
    if (board::sdUse()) {
        if (!s_fetchFile || fclose(s_fetchFile) != 0) job.writeFailed = true;
        s_fetchFile = nullptr;
        board::sdDone();
    } else {
        job.writeFailed = true;
    }
    FileStatus result = FileStatus::Done;
    if (job.writeFailed) {
        say(console, true, "writing to the card failed after %u bytes (full, or ejected?)", unsigned(job.done));
        result = FileStatus::WriteError;
    } else if (!ok) {
        say(console, true, "download stopped at %u of %u bytes", unsigned(job.done), unsigned(job.total));
        result = FileStatus::NoAnswer;
    } else if (expectedCrc && *expectedCrc != job.crc) {
        say(console, true, "the file that came is not the one sent (checksum %08x, expected %08x)", unsigned(job.crc),
            unsigned(*expectedCrc));
        result = FileStatus::BadChecksum;
    }
    if (result != FileStatus::Done) {
        if (board::sdUse()) {
            unlink(part);
            board::sdDone();
        }
        return result;
    }
    if (!cardSwapIn(part, file)) {
        say(console, true, "cannot give the file its name");
        return FileStatus::WriteError;
    }
    dataRemember(name, job.done, job.crc);
    cardInfoChanged();  // the phone hears of the file with its checksum
    const uint32_t ms = nowMs() - t0;
    say(console, false, "%s: %u bytes in %u.%u s (%u KB/s)", name, unsigned(job.done), unsigned(ms / 1000),
        unsigned(ms % 1000 / 100), unsigned(job.done / (ms ? ms : 1)));
    return FileStatus::Done;
}

// ---- the files of the project's list (pr/data_list.h) -------------------------
//
// The list says which files there are for the card and where; data.txt, on the
// card, which ones the device put there. From the two: whether there is
// something to download. The list is read when the card screen is opened; what
// it said is kept, so that a change of the card (a file from the phone, a
// format) is weighed again without asking the network.

constexpr char kRecordsName[] = "data.txt";
constexpr int kRecordsMax = 8;
constexpr int kListEntriesMax = 16;
constexpr size_t kFiles = size_t(pr::DataFile::Count);

std::mutex s_dataMutex;  // the records, the list as last read, the file being downloaded
pr::DataRecord s_records[kRecordsMax];
int s_recordCount = 0;
bool s_listKnown = false;        // the list was read since the start...
bool s_listHas[kFiles] = {};     // ... and has this file, in the format this firmware reads...
pr::DataEntry s_list[kFiles];    // ... here
proto::FileStateMsg s_dataReport;  // the file of the list being downloaded, or the last one, for the phone
bool s_dataReportValid = false;

std::atomic<bool> s_dataBusy{false};  // the list is being read, or its files downloaded: one at a time
std::atomic<uint8_t> s_news{uint8_t(pr::DataNews::Unknown)};
std::atomic<uint32_t> s_newBytes{0};
std::atomic<uint8_t> s_dataFile{0}, s_dataFileNo{0}, s_dataFileCount{0};
std::atomic<uint8_t> s_dataEnded{0};  // downloads of the list's files that ended...
std::atomic<bool> s_dataOk{false};    // ... and how the latest one went

// With s_dataMutex held. The card is taken for the reading.
void loadRecords() {
    if (s_recordsLoaded) return;
    s_recordCount = 0;
    char file[80], text[512];
    path(file, sizeof file, kRecordsName);
    if (!board::sdUse()) return;  // no card: nothing known, and asked again when there is one
    size_t len = 0;
    if (FILE* f = fopen(file, "rb")) {
        len = fread(text, 1, sizeof text, f);
        fclose(f);
    }
    board::sdDone();
    s_recordCount = pr::parseDataRecords(text, len, s_records, kRecordsMax);
    s_recordsLoaded = true;
}

// With s_dataMutex held.
void saveRecords() {
    char file[80], text[512];
    path(file, sizeof file, kRecordsName);
    const size_t len = pr::formatDataRecords(s_records, s_recordCount, text, sizeof text);
    if (!board::sdUse()) return;
    if (len == 0) {
        unlink(file);
    } else if (FILE* f = fopen(file, "wb")) {
        fwrite(text, 1, len, f);
        fclose(f);
    }
    board::sdDone();
}

// The size of a file in the device's folder: -1 when it is not there, -2 when
// there is no card to look at.
int64_t sizeOnCard(const char* name) {
    char file[80];
    path(file, sizeof file, name);
    if (!board::sdUse()) return -2;
    struct stat info;
    const int64_t size = stat(file, &info) == 0 ? int64_t(info.st_size) : -1;
    board::sdDone();
    return size;
}

// Which files of the list, as last read, the card lacks, and how much they
// are. False when there is no card to look at.
bool dataPlan(bool wanted[kFiles], uint32_t& bytes) {
    std::lock_guard<std::mutex> lock(s_dataMutex);
    loadRecords();
    bytes = 0;
    for (size_t i = 0; i < kFiles; ++i) {
        wanted[i] = false;
        if (!s_listHas[i]) continue;
        const int64_t size = sizeOnCard(pr::dataFileInfo(pr::DataFile(i)).name);  // the entry's own name
        if (size == -2) return false;
        if (pr::dataIsCurrent(s_list[i], size, s_records, s_recordCount)) continue;
        wanted[i] = true;
        bytes += s_list[i].size;
    }
    return true;
}

void setNews(pr::DataNews news, uint32_t bytes = 0) {
    s_newBytes = bytes;
    s_news = uint8_t(news);
}

// The list, straight from the project's pages.
struct ListText {
    char text[pr::kDataListMaxBytes];
    size_t len = 0;
    pr::DataEntry entries[kListEntriesMax];
};

bool listSink(void* ctx, const uint8_t* data, size_t len) {
    auto* list = static_cast<ListText*>(ctx);
    if (list->len + len > sizeof list->text) return false;  // not the list: it is a few lines
    memcpy(list->text + list->len, data, len);
    list->len += len;
    return true;
}

bool readList() {
    if (!net::wifiState().connected) return false;
    // Too large for the stack of a task, and needed for a moment: from the external RAM.
    void* room = heap_caps_malloc(sizeof(ListText), MALLOC_CAP_SPIRAM);
    if (!room) return false;
    auto* list = new (room) ListText;
    uint32_t total = 0;
    int count = -1;
    if (net::download(pr::kDataListUrl, listSink, list, total)) {
        count = pr::parseDataList(list->text, list->len, list->entries, kListEntriesMax);
    }
    if (count >= 0) {
        std::lock_guard<std::mutex> lock(s_dataMutex);
        for (size_t i = 0; i < kFiles; ++i) {
            const pr::DataFileInfo& info = pr::dataFileInfo(pr::DataFile(i));
            const pr::DataEntry* e = pr::pickData(list->entries, count, info.name, info.format);
            s_listHas[i] = e != nullptr;
            if (e) s_list[i] = *e;
        }
        s_listKnown = true;
    } else {
        ESP_LOGW(TAG, "the list of files did not come (%u bytes)", unsigned(list->len));
    }
    list->~ListText();
    heap_caps_free(room);
    return count >= 0;
}

// What the phone is told of the file being downloaded (FileState, with no
// window: it has nothing to send).
void reportFile(const pr::DataEntry* entry, proto::FileStatus status) {
    {
        std::lock_guard<std::mutex> lock(s_dataMutex);
        s_dataReport = proto::FileStateMsg();
        if (entry) {
            snprintf(s_dataReport.name, sizeof s_dataReport.name, "%s", entry->name);
            s_dataReport.size = entry->size;
        }
        s_dataReport.status = status;
        s_dataReportValid = true;
    }
    bleDataState();
}

// One file of the list onto the card.
proto::FileStatus getFile(const pr::DataEntry& entry) {
    // The one that is there stays until the new one is whole: room for both.
    uint32_t freeMb = 0;
    if (board::sdFreeMb(freeMb) && uint64_t(freeMb) * 1024 * 1024 < uint64_t(entry.size) + 1024 * 1024) {
        ESP_LOGW(TAG, "%s: %u bytes, and %u MB free on the card", entry.name, unsigned(entry.size), unsigned(freeMb));
        return proto::FileStatus::CardFull;
    }
    return fetchToCard(entry.url, entry.name, &entry.crc, false);
}

// Reads the list and says what is new; with `arg`, downloads it as well. In a
// task of its own: the screens follow it (dataState).
void dataTask(void* arg) {
    const bool get = arg != nullptr;
    bool ok = false;
    if (!readList()) {
        setNews(pr::DataNews::NoAnswer);
        if (get) reportFile(nullptr, proto::FileStatus::NoAnswer);
    } else {
        bool wanted[kFiles];
        uint32_t bytes = 0;
        bool card = dataPlan(wanted, bytes);
        if (card && get) {
            int count = 0, no = 0;
            for (bool w : wanted) count += w ? 1 : 0;
            s_dataFileCount = uint8_t(count);
            ok = true;
            for (size_t i = 0; i < kFiles; ++i) {
                if (!wanted[i]) continue;
                pr::DataEntry entry;
                {
                    std::lock_guard<std::mutex> lock(s_dataMutex);
                    entry = s_list[i];
                }
                s_fetchDone = 0;
                s_fetchTotal = entry.size;  // known before the server says it
                s_dataFile = uint8_t(i);
                s_dataFileNo = uint8_t(++no);
                reportFile(&entry, proto::FileStatus::Receiving);
                const proto::FileStatus result = getFile(entry);
                reportFile(&entry, result);
                if (result != proto::FileStatus::Done) ok = false;  // the others may still come
            }
            if (count == 0) reportFile(nullptr, proto::FileStatus::Done);  // nothing was missing
            card = dataPlan(wanted, bytes);
        }
        if (!card) {
            setNews(pr::DataNews::Unknown);
            if (get && !ok) reportFile(nullptr, proto::FileStatus::NoCard);
        } else {
            setNews(bytes ? pr::DataNews::New : pr::DataNews::UpToDate, bytes);
        }
    }
    if (get) {
        // The result first, then the count, then the end of the download: who
        // sees it over also sees it counted, with its result (see dataState).
        s_dataOk = ok;
        ++s_dataEnded;
        s_dataFileNo = 0;
        s_dataFileCount = 0;
        s_fetching = false;
    }
    s_dataBusy = false;
    vTaskDelete(nullptr);
}

bool dataClaim() {
    bool idle = false;
    return s_dataBusy.compare_exchange_strong(idle, true);
}

}  // namespace

bool cardFetch(const char* url, const char* name, const char* expectedCrcHex) {
    if (!fetchClaim()) {
        printf("a download is already running\n");
        return false;
    }
    const bool check = expectedCrcHex && expectedCrcHex[0];
    const uint32_t expected = check ? uint32_t(strtoul(expectedCrcHex, nullptr, 16)) : 0;
    const bool ok = fetchToCard(url, name, check ? &expected : nullptr, true) == proto::FileStatus::Done;
    s_fetching = false;
    return ok;
}

bool dataCheckStart() {
    if (s_fetching || !dataClaim()) return false;  // what is going on will say what is new when it ends
    setNews(pr::DataNews::Checking);
    // TLS needs room: as much as the task that fetches the aircraft.
    if (xTaskCreate(dataTask, "datalist", 8192, nullptr, 2, nullptr) != pdPASS) {
        ESP_LOGW(TAG, "the list of files: no memory to read it");
        setNews(pr::DataNews::NoAnswer);
        s_dataBusy = false;
        return false;
    }
    return true;
}

bool dataGetStart() {
    // (The menu offers it only when nothing is coming to the card and the list
    // has been read: something else can be going on only if the computer or the
    // phone asked for it that same moment.)
    const bool claimed = dataClaim();
    if (!claimed || !fetchClaim()) {
        ESP_LOGW(TAG, "the files of the list: another download is running");
        if (claimed) s_dataBusy = false;
        reportFile(nullptr, proto::FileStatus::Busy);
        s_dataOk = false;
        ++s_dataEnded;
        return false;
    }
    if (xTaskCreate(dataTask, "dataget", 8192, reinterpret_cast<void*>(1), 2, nullptr) != pdPASS) {
        ESP_LOGW(TAG, "the files of the list: no memory to download them");
        reportFile(nullptr, proto::FileStatus::Busy);
        s_dataOk = false;
        ++s_dataEnded;
        s_fetching = false;
        s_dataBusy = false;
        return false;
    }
    return true;
}

DataDownload dataState() {
    // Read in the reverse of the order they are written (the result, the count,
    // then the end of the download): one seen over is also seen counted, with
    // its result, and the screen never shows it neither going nor gone.
    DataDownload d;
    d.active = s_fetching;
    d.ended = s_dataEnded;
    d.ok = s_dataOk;
    d.done = s_fetchDone;
    d.total = s_fetchTotal;
    d.file = pr::DataFile(s_dataFile.load());
    d.fileNo = s_dataFileNo;
    d.fileCount = s_dataFileCount;
    d.news = pr::DataNews(s_news.load());
    d.newBytes = s_newBytes;
    return d;
}

bool dataFileReport(proto::FileStateMsg& out) {
    std::lock_guard<std::mutex> lock(s_dataMutex);
    if (!s_dataReportValid) return false;
    out = s_dataReport;
    if (out.status == proto::FileStatus::Receiving) out.written = out.next = s_fetchDone;
    else if (out.status == proto::FileStatus::Done) out.written = out.next = out.size;
    return true;
}

void dataRemember(const char* name, uint32_t size, uint32_t crc) {
    std::lock_guard<std::mutex> lock(s_dataMutex);
    loadRecords();
    if (!s_recordsLoaded) return;
    s_recordCount = pr::rememberData(s_records, s_recordCount, kRecordsMax, name, size, crc);
    saveRecords();
}

void dataCardChanged(proto::CardInfoMsg& info) {
    // The files this firmware downloads, as the card has them: for the phone.
    info.dataCount = 0;
    if (info.state == proto::CardState::Ready) {
        std::lock_guard<std::mutex> lock(s_dataMutex);
        loadRecords();
        for (size_t i = 0; i < kFiles && info.dataCount < proto::kCardDataMax; ++i) {
            const pr::DataFileInfo& file = pr::dataFileInfo(pr::DataFile(i));
            proto::CardData& d = info.data[info.dataCount++];
            snprintf(d.name, sizeof d.name, "%s", file.name);
            d.format = file.format;
            const int64_t size = sizeOnCard(file.name);
            d.size = size > 0 ? uint32_t(size) : 0;
            d.crcKnown = d.size && pr::recordedCrc(s_records, s_recordCount, file.name, d.size, d.crc);
        }
    }
    // And what the list said is weighed again, unless that is being done right now.
    if (!dataClaim()) return;
    bool known;
    {
        std::lock_guard<std::mutex> lock(s_dataMutex);
        known = s_listKnown;
    }
    bool wanted[kFiles];
    uint32_t bytes = 0;
    if (info.state != proto::CardState::Ready || !dataPlan(wanted, bytes)) {
        setNews(pr::DataNews::Unknown);
    } else if (known) {
        setNews(bytes ? pr::DataNews::New : pr::DataNews::UpToDate, bytes);
    }
    s_dataBusy = false;
}

static bool removeFile(const char* name) {
    if (!plainName(name)) return false;
    char file[80];
    path(file, sizeof file, name);
    // The map in use may be this very file: as in cardSwapIn.
    std::lock_guard<std::mutex> lock(state().mutex);
    if (!board::sdUse()) return false;
    closeFiles();
    const bool ok = unlink(file) == 0;
    board::sdDone();
    s_aircraftStale = true;  // the file that went may be the tables
    askCard(CardRequest::Look);
    return ok;
}

bool cardRemove(const char* name) {
    if (!removeFile(name)) return false;
    // What was written down of it goes with it: another file by that name may come.
    std::lock_guard<std::mutex> lock(s_dataMutex);
    loadRecords();
    const int kept = pr::forgetData(s_records, s_recordCount, name);
    if (s_recordsLoaded && kept != s_recordCount) {
        s_recordCount = kept;
        saveRecords();
    }
    return true;
}

void cardTest(uint32_t kb) {
    // What is written and what comes back, 4 KB each: one piece of the large
    // memory, for as long as the test lasts.
    constexpr size_t kPiece = 4096;
    const std::unique_ptr<uint8_t, void (*)(void*)> memory(static_cast<uint8_t*>(malloc(2 * kPiece)), free);
    if (!memory) {
        printf("no memory for the test\n");
        return;
    }
    uint8_t* const block = memory.get();
    uint8_t* const got = block + kPiece;
    char file[80];
    path(file, sizeof file, "test.tmp");
    const uint32_t total = kb * 1024u;
    const auto fill = [block](uint32_t at) {  // the bytes of the piece that starts at `at`
        uint32_t x = at * 2654435761u + 12345u;
        for (size_t i = 0; i < kPiece; ++i) {
            x ^= x << 13, x ^= x >> 17, x ^= x << 5;
            block[i] = uint8_t(x >> 24);
        }
    };
    if (!board::sdUse()) {
        printf("no card mounted\n");
        return;
    }
    char dir[64];
    path(dir, sizeof dir, "");
    mkdir(dir, 0777);
    FILE* f = fopen(file, "wb");
    if (f) setvbuf(f, nullptr, _IOFBF, 16 * 1024);  // as a download writes
    board::sdDone();
    if (!f) {
        printf("cannot make the file: %s\n", strerror(errno));
        return;
    }
    printf("card at %d kHz, %u KB to write\n", board::sdSpeedKhz(), unsigned(kb));
    fflush(stdout);
    uint32_t done = 0, t0 = nowMs(), longest = 0;
    bool ok = true;
    while (ok && done < total) {
        fill(done);
        const uint32_t t = nowMs();
        ok = board::sdUse();
        if (ok) {
            ok = fwrite(block, 1, kPiece, f) == kPiece;
            board::sdDone();
        }
        const uint32_t took = nowMs() - t;
        longest = std::max(longest, took);
        if (ok) done += kPiece;
        if (!ok || took >= 250) {
            printf("at %u KB a write took %u ms%s\n", unsigned(done / 1024), unsigned(took), ok ? "" : " and failed");
            fflush(stdout);
        }
    }
    const int writeErr = ok ? 0 : errno;
    bool closed = false;
    if (board::sdUse()) {
        const bool flushed = fflush(f) == 0 && fsync(fileno(f)) == 0;
        closed = (fclose(f) == 0) && flushed;
        board::sdDone();
    }
    const uint32_t ms = std::max<uint32_t>(nowMs() - t0, 1);
    if (!ok) printf("WRITE FAILED after %u bytes (%s)\n", unsigned(done), strerror(writeErr));
    else if (!closed) printf("WRITE FAILED at the end, closing the file\n");
    else printf("written in %u ms, %u KB/s, the longest write %u ms\n", unsigned(ms), unsigned(uint64_t(done) * 1000 / 1024 / ms), unsigned(longest));
    fflush(stdout);

    if (ok && closed) {
        uint32_t at = 0, wrong = 0, firstWrong = 0;
        bool readOk = board::sdUse();
        FILE* r = readOk ? fopen(file, "rb") : nullptr;
        if (readOk) board::sdDone();
        t0 = nowMs();
        while (r && at < total) {
            fill(at);
            if (!board::sdUse()) break;
            const size_t n = fread(got, 1, kPiece, r);
            board::sdDone();
            if (n != kPiece) break;
            if (memcmp(got, block, kPiece) != 0 && wrong++ == 0) firstWrong = at;
            at += kPiece;
        }
        if (r && board::sdUse()) {
            fclose(r);
            board::sdDone();
        }
        const uint32_t rms = std::max<uint32_t>(nowMs() - t0, 1);
        if (at < total) printf("READ FAILED after %u bytes\n", unsigned(at));
        else if (wrong) printf("READ BACK DIFFERENT: %u pieces of 4 KB, the first at byte %u\n", unsigned(wrong), unsigned(firstWrong));
        else printf("read back identical, %u KB/s\n", unsigned(uint64_t(at) * 1000 / 1024 / rms));
    }
    if (board::sdUse()) {
        remove(file);
        board::sdDone();
    }
}

void cardList() {
    if (!board::sdUse()) {
        printf("no card mounted\n");
        return;
    }
    char dir[64];
    path(dir, sizeof dir, "");
    DIR* d = opendir(dir);
    if (!d) {
        printf("the folder %s on the card does not open (%s)\n", kCardFolder, strerror(errno));
    } else {
        int n = 0;
        while (dirent* e = readdir(d)) {
            char file[336];
            snprintf(file, sizeof file, "%s/%s", dir, e->d_name);
            struct stat info = {};
            stat(file, &info);
            printf("%10ld  %s\n", long(info.st_size), e->d_name);
            ++n;
        }
        closedir(d);
        if (n == 0) printf("the folder %s is empty\n", kCardFolder);
    }
    board::sdDone();
}

void cardPrintLog(int lines) {
    if (!board::sdUse()) {
        printf("no card mounted\n");
        return;
    }
    char file[64];
    path(file, sizeof file, "log.txt");
    FILE* f = fopen(file, "r");
    if (!f) {
        printf("no log on the card\n");
    } else {
        // The tail: roughly 100 bytes a line, then whole lines only.
        fseek(f, 0, SEEK_END);
        const long size = ftell(f), from = size - long(lines) * 100;
        fseek(f, from > 0 ? from : 0, SEEK_SET);
        char line[200];
        if (from > 0) fgets(line, sizeof line, f);  // the rest of a line cut in two
        while (fgets(line, sizeof line, f)) fputs(line, stdout);
        fclose(f);
    }
    board::sdDone();
}

}  // namespace app
