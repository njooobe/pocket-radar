#include "pr/adsb_json.h"

#include <cstdlib>
#include <cmath>
#include <cstring>

namespace pr {

// ---------------------------------------------------------- JsonCursor ------

void JsonCursor::ws() {
    while (p_ < end_ && (*p_ == ' ' || *p_ == '\n' || *p_ == '\r' || *p_ == '\t')) ++p_;
}

bool JsonCursor::fail() {
    ok_ = false;
    p_ = end_;
    return false;
}

bool JsonCursor::beginObject() {
    ws();
    if (p_ >= end_ || *p_ != '{') return fail();
    ++p_;
    first_ = true;
    return true;
}

bool JsonCursor::beginArray() {
    ws();
    if (p_ >= end_ || *p_ != '[') return fail();
    ++p_;
    first_ = true;
    return true;
}

// Consumes either the closing bracket (returns false) or the separator before
// the next item (returns true).
bool JsonCursor::closeOrComma(char close) {
    ws();
    if (p_ >= end_) return fail();
    if (*p_ == close) {
        ++p_;
        first_ = false;
        return false;
    }
    if (!first_) {
        if (*p_ != ',') return fail();
        ++p_;
        ws();
    }
    first_ = false;
    return true;
}

bool JsonCursor::nextKey(char* key, size_t cap) {
    if (!ok_ || !closeOrComma('}')) return false;
    if (!readString(key, cap)) return false;
    ws();
    if (p_ >= end_ || *p_ != ':') return fail();
    ++p_;
    return true;
}

bool JsonCursor::nextElement() {
    return ok_ && closeOrComma(']');
}

bool JsonCursor::isString() {
    ws();
    return p_ < end_ && *p_ == '"';
}

bool JsonCursor::isNumber() {
    ws();
    return p_ < end_ && (*p_ == '-' || (*p_ >= '0' && *p_ <= '9'));
}

bool JsonCursor::isObject() {
    ws();
    return p_ < end_ && *p_ == '{';
}

bool JsonCursor::isArray() {
    ws();
    return p_ < end_ && *p_ == '[';
}

bool JsonCursor::readString(char* out, size_t cap) {
    ws();
    if (p_ >= end_ || *p_ != '"') return fail();
    ++p_;
    size_t n = 0;
    auto put = [&](char ch) {
        if (out && n + 1 < cap) out[n++] = ch;
    };
    while (p_ < end_ && *p_ != '"') {
        char ch = *p_++;
        if (ch != '\\') {
            put(ch);
            continue;
        }
        if (p_ >= end_) return fail();
        ch = *p_++;
        switch (ch) {
            case 'n': put('\n'); break;
            case 't': put('\t'); break;
            case 'r': put('\r'); break;
            case 'b': case 'f': put(' '); break;
            case 'u': {
                if (end_ - p_ < 4) return fail();
                char hexs[5] = {p_[0], p_[1], p_[2], p_[3], 0};
                p_ += 4;
                const uint32_t cp = uint32_t(std::strtoul(hexs, nullptr, 16));
                if (cp < 0x80) {
                    put(char(cp));
                } else if (cp < 0x800) {
                    put(char(0xC0 | (cp >> 6)));
                    put(char(0x80 | (cp & 0x3F)));
                } else {
                    put('?');  // outside what the display font can show
                }
                break;
            }
            default: put(ch); break;  // \" \\ \/
        }
    }
    if (p_ >= end_) return fail();
    ++p_;  // closing quote
    if (out && cap) {
        // Never leave half a UTF-8 sequence at a truncation point.
        size_t i = n;
        while (i > 0 && (static_cast<unsigned char>(out[i - 1]) & 0xC0) == 0x80) --i;
        if (i > 0) {
            const unsigned char lead = static_cast<unsigned char>(out[i - 1]);
            const size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
            if (need > 1 && n - (i - 1) < need) n = i - 1;
        }
        out[n] = 0;
    }
    return true;
}

bool JsonCursor::readNumber(double& out) {
    ws();
    char buf[40];
    size_t n = 0;
    while (p_ < end_ && n + 1 < sizeof buf) {
        const char ch = *p_;
        const bool numeric = (ch >= '0' && ch <= '9') || ch == '-' || ch == '+' || ch == '.' ||
                             ch == 'e' || ch == 'E';
        if (!numeric) break;
        buf[n++] = ch;
        ++p_;
    }
    if (n == 0) return fail();
    buf[n] = 0;
    out = std::strtod(buf, nullptr);
    return true;
}

bool JsonCursor::skipValue() {
    ws();
    if (p_ >= end_) return fail();
    if (*p_ == '"') return readString(nullptr, 0);
    if (*p_ == '{' || *p_ == '[') {
        int depth = 0;
        while (p_ < end_) {
            const char ch = *p_;
            if (ch == '"') {
                if (!readString(nullptr, 0)) return false;
                continue;
            }
            ++p_;
            if (ch == '{' || ch == '[') ++depth;
            else if (ch == '}' || ch == ']') {
                if (--depth == 0) {
                    first_ = false;
                    return true;
                }
            }
        }
        return fail();
    }
    // number, true, false, null
    const char* start = p_;
    while (p_ < end_ && *p_ != ',' && *p_ != '}' && *p_ != ']' && *p_ != ' ' && *p_ != '\n' &&
           *p_ != '\r' && *p_ != '\t') {
        ++p_;
    }
    return p_ > start ? true : fail();
}

// ------------------------------------------------------------ aircraft ------

namespace {

void trimRight(char* s) {
    size_t n = std::strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
}

// Returns true when the object carried a position.
// The services are run by volunteers and the numbers come from the aircraft
// themselves: whatever arrives is brought into a range the rest can rely on.
double clampNum(double v, double lo, double hi) {
    if (!(v >= lo)) return lo;  // also catches NaN
    return v > hi ? hi : v;
}

bool parseOne(JsonCursor& c, Aircraft& a, float& ageSec) {
    if (!c.beginObject()) return false;
    char key[24];
    char tmp[16];
    double v = 0;
    bool hasLat = false, hasLon = false, hasBaro = false, hasBaroRate = false;
    ageSec = 0;
    while (c.nextKey(key, sizeof key)) {
        if (!std::strcmp(key, "hex")) {
            c.readString(tmp, sizeof tmp);
            const char* h = tmp[0] == '~' ? tmp + 1 : tmp;
            a.hex = uint32_t(std::strtoul(h, nullptr, 16));
            if (tmp[0] == '~') a.hex |= 0x01000000;  // not a real ICAO address: keep it distinct
        } else if (!std::strcmp(key, "flight")) {
            c.readString(a.callsign, sizeof a.callsign);
            trimRight(a.callsign);
        } else if (!std::strcmp(key, "t")) {
            c.readString(a.type, sizeof a.type);
        } else if (!std::strcmp(key, "r")) {
            c.readString(a.reg, sizeof a.reg);
        } else if (!std::strcmp(key, "lat") && c.isNumber()) {
            c.readNumber(v);
            a.pos.lat = v;
            hasLat = true;
        } else if (!std::strcmp(key, "lon") && c.isNumber()) {
            c.readNumber(v);
            a.pos.lon = v;
            hasLon = true;
        } else if (!std::strcmp(key, "alt_baro")) {
            if (c.isNumber()) {
                c.readNumber(v);
                a.altFt = int32_t(clampNum(v, -5000, 200000));
                hasBaro = true;
            } else {
                c.skipValue();  // "ground"
                a.onGround = true;
                a.altFt = 0;
                hasBaro = true;
            }
        } else if (!std::strcmp(key, "alt_geom") && c.isNumber()) {
            c.readNumber(v);
            if (!hasBaro) a.altFt = int32_t(clampNum(v, -5000, 200000));
        } else if (!std::strcmp(key, "gs") && c.isNumber()) {
            c.readNumber(v);
            a.gsKt = float(clampNum(v, 0, 5000));
        } else if (!std::strcmp(key, "track") && c.isNumber()) {
            c.readNumber(v);
            a.trackDeg = float(clampNum(v, 0, 360));
            a.hasTrack = true;
        } else if (!std::strcmp(key, "true_heading") && c.isNumber()) {
            c.readNumber(v);
            if (!a.hasTrack) {
                a.trackDeg = float(clampNum(v, 0, 360));
                a.hasTrack = true;
            }
        } else if (!std::strcmp(key, "baro_rate") && c.isNumber()) {
            c.readNumber(v);
            a.vrateFpm = int16_t(clampNum(v, -32000, 32000));
            hasBaroRate = true;
        } else if (!std::strcmp(key, "geom_rate") && c.isNumber()) {
            c.readNumber(v);
            if (!hasBaroRate) a.vrateFpm = int16_t(clampNum(v, -32000, 32000));
        } else if (!std::strcmp(key, "category")) {
            c.readString(tmp, sizeof tmp);
            a.category = uint8_t(std::strtoul(tmp, nullptr, 16));
        } else if (!std::strcmp(key, "squawk") && c.isString()) {
            c.readString(tmp, sizeof tmp);
            a.emergency = Aircraft::emergencyOf(tmp);
        } else if (!std::strcmp(key, "seen_pos") && c.isNumber()) {
            c.readNumber(v);
            ageSec = float(clampNum(v, 0, 3600));
        } else {
            c.skipValue();
        }
        if (!c.ok()) return false;
    }
    // A position that is not on Earth is no position (and must not reach the map maths).
    const bool onEarth = std::fabs(a.pos.lat) <= 90.0 && std::fabs(a.pos.lon) <= 180.0;
    return hasLat && hasLon && onEarth && a.hex != 0;
}

}  // namespace

int parseAircraftJson(const char* text, size_t len, AircraftFn fn, void* ctx) {
    JsonCursor c(text, len);
    if (!c.beginObject()) return -1;
    char key[24];
    int count = 0;
    bool sawList = false;
    while (c.nextKey(key, sizeof key)) {
        if (!std::strcmp(key, "ac") || !std::strcmp(key, "aircraft")) {
            if (!c.isArray()) {  // "ac": null when the area is empty
                c.skipValue();
                sawList = true;
                continue;
            }
            if (!c.beginArray()) return -1;
            sawList = true;
            while (c.nextElement()) {
                if (!c.isObject()) {
                    c.skipValue();
                    continue;
                }
                Aircraft a;
                float age = 0;
                const bool hasPos = parseOne(c, a, age);
                if (!c.ok()) return -1;
                if (hasPos) {
                    fn(ctx, a, age);
                    ++count;
                }
            }
        } else {
            c.skipValue();
        }
        if (!c.ok()) return -1;
    }
    return (c.ok() && sawList) ? count : -1;
}

// --------------------------------------------------------------- route ------

namespace {

// Returns true when the airport's coordinates were present.
bool parseAirport(JsonCursor& c, char* iata, size_t iataCap, char* city, size_t cityCap, LatLon& pos) {
    if (!c.beginObject()) return false;
    char key[24];
    bool hasLat = false, hasLon = false;
    while (c.nextKey(key, sizeof key)) {
        if (!std::strcmp(key, "iata_code") && c.isString()) c.readString(iata, iataCap);
        else if (!std::strcmp(key, "municipality") && c.isString()) c.readString(city, cityCap);
        else if (!std::strcmp(key, "latitude") && c.isNumber()) hasLat = c.readNumber(pos.lat);
        else if (!std::strcmp(key, "longitude") && c.isNumber()) hasLon = c.readNumber(pos.lon);
        else c.skipValue();
    }
    return hasLat && hasLon;
}

void parseFlightRoute(JsonCursor& c, Route& out) {
    if (!c.beginObject()) return;
    char key[24];
    bool fromOk = false, toOk = false;
    while (c.nextKey(key, sizeof key)) {
        if (!std::strcmp(key, "origin") && c.isObject()) {
            fromOk = parseAirport(c, out.from, sizeof out.from, out.fromName, sizeof out.fromName, out.fromPos);
        } else if (!std::strcmp(key, "destination") && c.isObject()) {
            toOk = parseAirport(c, out.to, sizeof out.to, out.toName, sizeof out.toName, out.toPos);
        } else if (!std::strcmp(key, "airline") && c.isObject()) {
            if (!c.beginObject()) return;
            char k2[24];
            while (c.nextKey(k2, sizeof k2)) {
                if (!std::strcmp(k2, "name") && c.isString()) c.readString(out.airline, sizeof out.airline);
                else c.skipValue();
            }
        } else {
            c.skipValue();
        }
    }
    out.hasAirports = fromOk && toOk;
}

}  // namespace

bool parseRouteJson(const char* text, size_t len, Route& out) {
    JsonCursor c(text, len);
    out.state = Route::State::NotFound;
    if (!c.beginObject()) return false;
    char key[24];
    while (c.nextKey(key, sizeof key)) {
        if (!std::strcmp(key, "response") && c.isObject()) {
            if (!c.beginObject()) return false;
            char k2[24];
            while (c.nextKey(k2, sizeof k2)) {
                if (!std::strcmp(k2, "flightroute") && c.isObject()) parseFlightRoute(c, out);
                else c.skipValue();
            }
        } else {
            c.skipValue();
        }
        if (!c.ok()) return false;
    }
    if (!c.ok()) return false;
    if (out.from[0] && out.to[0]) out.state = Route::State::Known;
    return true;
}

}  // namespace pr
