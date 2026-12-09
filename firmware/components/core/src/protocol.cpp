#include "pr/protocol.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "pr/settings.h"  // put16/put32/get16/get32

namespace pr {
namespace proto {

namespace {

constexpr uint32_t kHexOnGround = 0x80000000u;
constexpr uint32_t kHexHasTrack = 0x40000000u;
constexpr uint32_t kHexMask = 0x01FFFFFFu;  // ICAO address + "not ICAO" bit

int32_t e5(double deg) { return int32_t(std::lround(deg * 1e5)); }

template <typename T>
T clampTo(double v, double lo, double hi) {
    return T(std::lround(std::max(lo, std::min(hi, v))));
}

// Copies a C string into a fixed, NUL-padded field.
void putText(uint8_t* out, const char* s, size_t field) {
    const size_t n = std::min(std::strlen(s), field);
    std::memcpy(out, s, n);
    std::memset(out + n, 0, field - n);
}

// Reads a fixed field into a C string of capacity field + 1.
void getText(const uint8_t* in, char* out, size_t field) {
    std::memcpy(out, in, field);
    out[field] = 0;
}

}  // namespace

// --------------------------------------------------------------- packets ----

Fragmenter::Fragmenter(const uint8_t* msg, size_t len, size_t maxPacket)
    : msg_(msg), len_(len), max_(std::max<size_t>(maxPacket, 2)) {}

size_t Fragmenter::next(uint8_t* out) {
    if (done_) return 0;
    const size_t chunk = std::min(len_ - pos_, max_ - 1);
    uint8_t flags = 0;
    if (pos_ == 0) flags |= kFirst;
    if (pos_ + chunk >= len_) {
        flags |= kLast;
        done_ = true;
    }
    out[0] = flags;
    std::memcpy(out + 1, msg_ + pos_, chunk);
    pos_ += chunk;
    return chunk + 1;
}

void Reassembler::reset() {
    buf_.clear();
    active_ = false;
}

bool Reassembler::push(const uint8_t* packet, size_t len) {
    if (len < 1) return false;
    const uint8_t flags = packet[0];
    if (flags & kFirst) {
        buf_.clear();
        active_ = true;
    }
    if (!active_) return false;  // middle of a message we never saw the start of
    if (buf_.size() + (len - 1) > kMaxMessage) {
        reset();
        return false;
    }
    buf_.insert(buf_.end(), packet + 1, packet + len);
    if (flags & kLast) {
        active_ = false;
        return !buf_.empty();
    }
    return false;
}

// --------------------------------------------------------------- traffic ----

void encodeTrafficRecord(const Aircraft& a, float ageSec, uint8_t* out) {
    uint32_t hexField = a.hex & kHexMask;
    if (a.onGround) hexField |= kHexOnGround;
    if (a.hasTrack) hexField |= kHexHasTrack;
    put32(out, hexField);
    put32(out + 4, uint32_t(e5(a.pos.lat)));
    put32(out + 8, uint32_t(e5(a.pos.lon)));
    put16(out + 12, uint16_t(clampTo<int16_t>(a.altFt / 25.0, -32768, 32767)));
    put16(out + 14, clampTo<uint16_t>(a.gsKt * 10.0, 0, 65535));
    put16(out + 16, clampTo<uint16_t>(std::fmod(a.trackDeg + 360.0, 360.0) * 100.0, 0, 35999));
    put16(out + 18, uint16_t(a.vrateFpm));
    out[20] = a.category;
    out[21] = clampTo<uint8_t>(ageSec * 10.0, 0, 255);
    putText(out + 22, a.type, 4);
    putText(out + 26, a.callsign, 8);
    putText(out + 34, a.reg, 9);
    out[43] = a.emergency;
}

void decodeTrafficRecord(const uint8_t* in, Aircraft& a, float& ageSec) {
    a = Aircraft();
    const uint32_t hexField = get32(in);
    a.hex = hexField & kHexMask;
    a.onGround = (hexField & kHexOnGround) != 0;
    a.hasTrack = (hexField & kHexHasTrack) != 0;
    a.pos.lat = int32_t(get32(in + 4)) / 1e5;
    a.pos.lon = int32_t(get32(in + 8)) / 1e5;
    a.altFt = int32_t(int16_t(get16(in + 12))) * 25;
    a.gsKt = get16(in + 14) / 10.0f;
    a.trackDeg = get16(in + 16) / 100.0f;
    a.vrateFpm = int16_t(get16(in + 18));
    a.category = in[20];
    ageSec = in[21] / 10.0f;
    getText(in + 22, a.type, 4);
    getText(in + 26, a.callsign, 8);
    getText(in + 34, a.reg, 9);
    a.emergency = in[43] <= 3 ? in[43] : 0;
}

// -------------------------------------------------------------- messages ----

size_t encodeHello(const Hello& h, uint8_t* out) {
    out[0] = uint8_t(Msg::Hello);
    out[1] = h.version;
    put32(out + 2, h.unixTime);
    put16(out + 6, uint16_t(h.tzOffsetMin));
    return 8;
}

bool decodeHello(const uint8_t* msg, size_t len, Hello& h) {
    if (len < 8 || msg[0] != uint8_t(Msg::Hello)) return false;
    h.version = msg[1];
    h.unixTime = get32(msg + 2);
    h.tzOffsetMin = int16_t(get16(msg + 6));
    return true;
}

size_t encodeStatus(const StatusMsg& s, uint8_t* out) {
    out[0] = uint8_t(Msg::Status);
    out[1] = s.version;
    out[2] = s.fw[0];
    out[3] = s.fw[1];
    out[4] = s.fw[2];
    out[5] = s.battery;
    out[6] = s.flags;
    return 7;
}

bool decodeStatus(const uint8_t* msg, size_t len, StatusMsg& s) {
    if (len < 7 || msg[0] != uint8_t(Msg::Status)) return false;
    s.version = msg[1];
    s.fw[0] = msg[2];
    s.fw[1] = msg[3];
    s.fw[2] = msg[4];
    s.battery = msg[5];
    s.flags = msg[6];
    return true;
}

size_t encodeView(const ViewMsg& v, uint8_t* out) {
    out[0] = uint8_t(Msg::View);
    put32(out + 1, uint32_t(e5(v.center.lat)));
    put32(out + 5, uint32_t(e5(v.center.lon)));
    put16(out + 9, v.radiusNm);
    out[11] = v.refreshSec;
    out[12] = v.flags;
    return 13;
}

bool decodeView(const uint8_t* msg, size_t len, ViewMsg& v) {
    if (len < 13 || msg[0] != uint8_t(Msg::View)) return false;
    v.center.lat = int32_t(get32(msg + 1)) / 1e5;
    v.center.lon = int32_t(get32(msg + 5)) / 1e5;
    v.radiusNm = get16(msg + 9);
    v.refreshSec = msg[11];
    v.flags = msg[12];
    return true;
}

size_t encodeRouteReq(const char* callsign, uint8_t* out) {
    out[0] = uint8_t(Msg::RouteReq);
    putText(out + 1, callsign, 8);
    return 9;
}

bool decodeRouteReq(const uint8_t* msg, size_t len, char callsign[9]) {
    if (len < 9 || msg[0] != uint8_t(Msg::RouteReq)) return false;
    getText(msg + 1, callsign, 8);
    return true;
}

size_t encodeRoute(const Route& r, uint8_t* out) {
    const bool known = r.state == Route::State::Known;
    out[0] = uint8_t(Msg::Route);
    out[1] = uint8_t((known ? 1 : 0) | (known && r.hasAirports ? 2 : 0));
    putText(out + 2, r.callsign, 8);
    putText(out + 10, r.from, 4);
    putText(out + 14, r.to, 4);
    putText(out + 18, r.fromName, 16);
    putText(out + 34, r.toName, 16);
    putText(out + 50, r.airline, 16);
    const bool pos = out[1] & 2;
    put32(out + 66, pos ? uint32_t(e5(r.fromPos.lat)) : 0);
    put32(out + 70, pos ? uint32_t(e5(r.fromPos.lon)) : 0);
    put32(out + 74, pos ? uint32_t(e5(r.toPos.lat)) : 0);
    put32(out + 78, pos ? uint32_t(e5(r.toPos.lon)) : 0);
    return kRouteMsgSize;
}

bool decodeRoute(const uint8_t* msg, size_t len, Route& r) {
    if (len < kRouteMsgBase || msg[0] != uint8_t(Msg::Route)) return false;
    r = Route();
    r.state = (msg[1] & 1) ? Route::State::Known : Route::State::NotFound;
    getText(msg + 2, r.callsign, 8);
    char iata[5];
    getText(msg + 10, iata, 4);
    std::memcpy(r.from, iata, 3);
    r.from[3] = 0;
    getText(msg + 14, iata, 4);
    std::memcpy(r.to, iata, 3);
    r.to[3] = 0;
    getText(msg + 18, r.fromName, 16);
    getText(msg + 34, r.toName, 16);
    getText(msg + 50, r.airline, 16);
    if ((msg[1] & 2) && len >= kRouteMsgSize) {
        r.fromPos = {int32_t(get32(msg + 66)) / 1e5, int32_t(get32(msg + 70)) / 1e5};
        r.toPos = {int32_t(get32(msg + 74)) / 1e5, int32_t(get32(msg + 78)) / 1e5};
        r.hasAirports = true;
    }
    return true;
}

size_t encodeLocation(const LatLon& p, uint8_t* out) {
    out[0] = uint8_t(Msg::Location);
    put32(out + 1, uint32_t(e5(p.lat)));
    put32(out + 5, uint32_t(e5(p.lon)));
    return 9;
}

bool decodeLocation(const uint8_t* msg, size_t len, LatLon& p) {
    if (len < 9 || msg[0] != uint8_t(Msg::Location)) return false;
    p.lat = int32_t(get32(msg + 1)) / 1e5;
    p.lon = int32_t(get32(msg + 5)) / 1e5;
    return true;
}

size_t encodeRouteAlertsMsg(Msg type, const RouteAlerts& a, uint8_t* out) {
    out[0] = uint8_t(type);
    return 1 + encodeRouteAlerts(a, out + 1, kRouteAlertsMaxBytes);
}

bool decodeRouteAlertsMsg(const uint8_t* msg, size_t len, Msg type, RouteAlerts& a) {
    if (len < 1 || msg[0] != uint8_t(type)) return false;
    return decodeRouteAlerts(msg + 1, len - 1, a);
}

// ------------------------------------------------------------------ files ----

namespace {

struct CrcTable {
    uint32_t v[256];
    constexpr CrcTable() : v() {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            v[i] = c;
        }
    }
};
constexpr CrcTable kCrcTable;

}  // namespace

uint32_t crc32(uint32_t crc, const uint8_t* data, size_t len) {
    crc = ~crc;
    for (size_t i = 0; i < len; ++i) crc = kCrcTable.v[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

bool plainFileName(const char* name) {
    const size_t n = std::strlen(name);
    if (n == 0 || n > kFileNameField || name[0] == '.') return false;
    for (size_t i = 0; i < n; ++i) {
        const char c = name[i];
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
                        c == '-' || c == '_';
        if (!ok) return false;
    }
    return true;
}

size_t encodeFileBegin(const FileBeginMsg& f, uint8_t* out) {
    out[0] = uint8_t(Msg::FileBegin);
    putText(out + 1, f.name, kFileNameField);
    put32(out + 17, f.size);
    put32(out + 21, f.crc);
    return kFileBeginSize;
}

bool decodeFileBegin(const uint8_t* msg, size_t len, FileBeginMsg& f) {
    if (len < kFileBeginSize || msg[0] != uint8_t(Msg::FileBegin)) return false;
    getText(msg + 1, f.name, kFileNameField);
    f.size = get32(msg + 17);
    f.crc = get32(msg + 21);
    return true;
}

size_t encodeFileDataHeader(uint32_t offset, uint8_t* out) {
    out[0] = uint8_t(Msg::FileData);
    put32(out + 1, offset);
    return kFileDataHeader;
}

bool decodeFileData(const uint8_t* msg, size_t len, uint32_t& offset, const uint8_t*& data, size_t& dataLen) {
    if (len < kFileDataHeader || msg[0] != uint8_t(Msg::FileData)) return false;
    offset = get32(msg + 1);
    data = msg + kFileDataHeader;
    dataLen = len - kFileDataHeader;
    return true;
}

size_t encodeCardAsk(const CardAskMsg& a, uint8_t* out) {
    out[0] = uint8_t(Msg::CardAsk);
    out[1] = uint8_t(a.action);
    putText(out + 2, a.name, kFileNameField);
    return kCardAskSize;
}

bool decodeCardAsk(const uint8_t* msg, size_t len, CardAskMsg& a) {
    if (len < 2 || msg[0] != uint8_t(Msg::CardAsk)) return false;
    a.action = CardAction(msg[1]);
    if (len >= kCardAskSize) getText(msg + 2, a.name, kFileNameField);
    else a.name[0] = 0;
    return true;
}

size_t encodeFileState(const FileStateMsg& s, uint8_t* out) {
    out[0] = uint8_t(Msg::FileState);
    putText(out + 1, s.name, kFileNameField);
    put32(out + 17, s.size);
    put32(out + 21, s.next);
    put32(out + 25, s.written);
    put32(out + 29, s.window);
    out[33] = uint8_t(s.status);
    return kFileStateSize;
}

bool decodeFileState(const uint8_t* msg, size_t len, FileStateMsg& s) {
    if (len < kFileStateSize || msg[0] != uint8_t(Msg::FileState)) return false;
    getText(msg + 1, s.name, kFileNameField);
    s.size = get32(msg + 17);
    s.next = get32(msg + 21);
    s.written = get32(msg + 25);
    s.window = get32(msg + 29);
    s.status = FileStatus(msg[33]);
    return true;
}

size_t encodeCardInfo(const CardInfoMsg& c, uint8_t* out) {
    const int n = std::min<int>(c.fileCount, kCardFilesMax);
    out[0] = uint8_t(Msg::CardInfo);
    out[1] = uint8_t(c.state);
    put32(out + 2, c.sizeMb);
    put32(out + 6, c.freeMb);
    putText(out + 10, c.firmware, kFileNameField);
    out[26] = uint8_t(n);
    uint8_t* p = out + kCardInfoBase;
    for (int i = 0; i < n; ++i, p += kCardFileSize) {
        putText(p, c.files[i].name, kFileNameField);
        put32(p + kFileNameField, c.files[i].size);
    }
    const int data = std::min<int>(c.dataCount, kCardDataMax);
    *p++ = uint8_t(data);
    for (int i = 0; i < data; ++i, p += kCardDataSize) {
        const CardData& d = c.data[i];
        putText(p, d.name, kFileNameField);
        put16(p + kFileNameField, d.format);
        put32(p + kFileNameField + 2, d.size);
        put32(p + kFileNameField + 6, d.crc);
        p[kFileNameField + 10] = d.crcKnown ? 1 : 0;
    }
    return size_t(p - out);
}

bool decodeCardInfo(const uint8_t* msg, size_t len, CardInfoMsg& c) {
    if (len < kCardInfoBase || msg[0] != uint8_t(Msg::CardInfo)) return false;
    c = CardInfoMsg();
    c.state = CardState(msg[1]);
    c.sizeMb = get32(msg + 2);
    c.freeMb = get32(msg + 6);
    getText(msg + 10, c.firmware, kFileNameField);
    const size_t fit = (len - kCardInfoBase) / kCardFileSize;  // a shorter message lists fewer files
    c.fileCount = uint8_t(std::min<size_t>({msg[26], size_t(kCardFilesMax), fit}));
    const uint8_t* p = msg + kCardInfoBase;
    for (int i = 0; i < c.fileCount; ++i, p += kCardFileSize) {
        getText(p, c.files[i].name, kFileNameField);
        c.files[i].size = get32(p + kFileNameField);
    }
    // What follows the files the message announced (an older firmware: nothing).
    const size_t at = kCardInfoBase + size_t(msg[26]) * kCardFileSize;
    if (len > at) {
        const size_t dataFit = (len - at - 1) / kCardDataSize;
        c.dataCount = uint8_t(std::min<size_t>({msg[at], size_t(kCardDataMax), dataFit}));
        p = msg + at + 1;
        for (int i = 0; i < c.dataCount; ++i, p += kCardDataSize) {
            CardData& d = c.data[i];
            getText(p, d.name, kFileNameField);
            d.format = get16(p + kFileNameField);
            d.size = get32(p + kFileNameField + 2);
            d.crc = get32(p + kFileNameField + 6);
            d.crcKnown = (p[kFileNameField + 10] & 1) != 0;
        }
    }
    return true;
}

}  // namespace proto
}  // namespace pr
