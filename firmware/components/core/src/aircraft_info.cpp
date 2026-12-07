#include "pr/aircraft_info.h"

#include <cstring>

#include "pr/settings.h"  // get16/get32

namespace pr {

namespace {

constexpr size_t kHeaderSize = 36;
constexpr size_t kTypeSize = 12;      // designator (4), kind, engines, engine kind, weight, name (u32)
constexpr size_t kOperatorSize = 8;   // callsign prefix (3), 0, name (u32)

}  // namespace

bool AircraftInfo::open(const uint8_t* data, size_t size) {
    data_ = nullptr;
    if (!data || size < kHeaderSize || std::memcmp(data, "PRAC", 4) != 0) return false;
    if (get16(data + 4) != kAircraftFormatVersion) return false;
    types_ = get32(data + 8);
    typesAt_ = get32(data + 12);
    operators_ = get32(data + 16);
    operatorsAt_ = get32(data + 20);
    textAt_ = get32(data + 24);
    textSize_ = get32(data + 28);
    // Every table inside the file, and the names ending with a zero: a file cut
    // short or damaged must not send a reader past its end.
    const auto inside = [size](uint64_t at, uint64_t count, uint64_t each) { return at <= size && count * each <= size - at; };
    if (!inside(typesAt_, types_, kTypeSize) || !inside(operatorsAt_, operators_, kOperatorSize)) return false;
    if (textSize_ == 0 || !inside(textAt_, textSize_, 1) || data[textAt_ + textSize_ - 1] != 0) return false;
    data_ = data;
    return true;
}

const char* AircraftInfo::text(uint32_t offset) const {
    return offset < textSize_ ? reinterpret_cast<const char*>(data_ + textAt_ + offset) : "";
}

// The record whose first `keyLen` bytes are `key` (shorter keys end with zeros), in a table sorted by them.
const uint8_t* AircraftInfo::find(uint32_t offset, uint32_t count, size_t recordSize, const char* key, size_t keyLen) const {
    uint32_t lo = 0, hi = count;
    while (lo < hi) {
        const uint32_t mid = lo + (hi - lo) / 2;
        const uint8_t* record = data_ + offset + size_t(mid) * recordSize;
        const int order = std::memcmp(record, key, keyLen);
        if (order == 0) return record;
        if (order < 0) lo = mid + 1;
        else hi = mid;
    }
    return nullptr;
}

bool AircraftInfo::type(const char* designator, Type& out) const {
    out = Type();
    const size_t len = designator ? std::strlen(designator) : 0;
    if (!data_ || len == 0 || len > 4) return false;
    char key[4] = {};
    std::memcpy(key, designator, len);
    const uint8_t* record = find(typesAt_, types_, kTypeSize, key, sizeof key);
    if (!record) return false;
    out.kind = char(record[4]);
    out.engines = char(record[5]);
    out.engineKind = char(record[6]);
    out.weight = char(record[7]);
    out.name = text(get32(record + 8));
    return true;
}

const char* AircraftInfo::airline(const char* callsign) const {
    if (!data_ || !callsign) return nullptr;
    for (int i = 0; i < 3; ++i) {
        if (callsign[i] < 'A' || callsign[i] > 'Z') return nullptr;
    }
    if (callsign[3] < '0' || callsign[3] > '9') return nullptr;  // "IABCD" is a registration, "ITY894" a flight
    const uint8_t* record = find(operatorsAt_, operators_, kOperatorSize, callsign, 3);
    if (!record) return nullptr;
    const char* name = text(get32(record + 4));
    return name[0] ? name : nullptr;
}

}  // namespace pr
