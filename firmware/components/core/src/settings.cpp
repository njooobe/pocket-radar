#include "pr/settings.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "pr/font.h"

namespace pr {

void put16(uint8_t* p, uint16_t v) {
    p[0] = uint8_t(v);
    p[1] = uint8_t(v >> 8);
}
void put32(uint8_t* p, uint32_t v) {
    p[0] = uint8_t(v);
    p[1] = uint8_t(v >> 8);
    p[2] = uint8_t(v >> 16);
    p[3] = uint8_t(v >> 24);
}
uint16_t get16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
uint32_t get32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

namespace {
// Chosen so that the widest view still fits one 250 NM query to the data service.
const float kZoomWidthKm[kZoomCount] = {600, 300, 150, 75, 40, 20, 10, 5};
const int kZoomBarKm[kZoomCount] = {100, 50, 25, 10, 10, 5, 2, 1};
}  // namespace

float zoomWidthKm(int zoom) {
    return kZoomWidthKm[std::max(0, std::min(kZoomCount - 1, zoom))];
}

int zoomScaleBarKm(int zoom) {
    return kZoomBarKm[std::max(0, std::min(kZoomCount - 1, zoom))];
}

namespace {

// The same name on the display, which has one case only.
bool sameName(const char* a, const char* b) {
    for (;; ++a, ++b) {
        const char x = *a >= 'a' && *a <= 'z' ? char(*a - 32) : *a;
        const char y = *b >= 'a' && *b <= 'z' ? char(*b - 32) : *b;
        if (x != y) return false;
        if (!x) return true;
    }
}

bool nameTaken(const char* name, const Place* places, int count) {
    for (int i = 0; i < count; ++i) {
        if (sameName(name, places[i].name)) return true;
    }
    return false;
}

}  // namespace

void uniquePlaceName(char* name, const Place* places, int count) {
    if (!name[0] || !nameTaken(name, places, count)) return;  // no name: nothing to tell apart
    char base[Place::kNameMax + 1];
    std::strcpy(base, name);
    for (int n = 2;; ++n) {  // one of the first count + 1 numbers is free
        char number[8];
        const int digits = std::snprintf(number, sizeof number, " %d", n);
        size_t len = utf8Fit(base, std::strlen(base), Place::kNameMax - size_t(digits));
        while (len > 0 && base[len - 1] == ' ') --len;
        std::memcpy(name, base, len);
        std::strcpy(name + len, number);
        if (!nameTaken(name, places, count)) return;
    }
}

void Settings::setDefaults() {
    *this = Settings();
    placeCount = 1;
    std::strcpy(places[0].name, "ROME");
    places[0].pos = {41.9028, 12.4964};
}

void Settings::sanitize() {
    if (placeCount > kMaxPlaces) placeCount = kMaxPlaces;
    if (placeCount == 0) {
        placeCount = 1;
        std::strcpy(places[0].name, "ROME");
        places[0].pos = {41.9028, 12.4964};
    }
    for (int i = 0; i < placeCount; ++i) {
        Place& p = places[i];
        p.name[sizeof p.name - 1] = 0;
        if (!std::isfinite(p.pos.lat) || !std::isfinite(p.pos.lon)) p.pos = {0, 0};
        p.pos.lat = std::max(-kMaxLat, std::min(kMaxLat, p.pos.lat));
        p.pos.lon = wrap180(p.pos.lon);
    }
    // Two places with one name could not be told apart in the menu or the app:
    // the later one takes a number, wherever the list comes from.
    for (int i = 1; i < placeCount; ++i) uniquePlaceName(places[i].name, places, i);
    if (activePlace != kFollowPhone && activePlace >= placeCount) activePlace = 0;
    if (zoom >= kZoomCount) zoom = kZoomCount - 1;
    if (brightness > 100) brightness = 100;
    if (brightness < 5) brightness = 5;
    if (uint8_t(filter) >= uint8_t(Filter::Count)) filter = Filter::All;
    if (uint8_t(trails) >= uint8_t(Trails::Count)) trails = Trails::Selected;
    if (uint8_t(runways) >= uint8_t(Runways::Count)) runways = Runways::Approach;
    if (uint8_t(relief) >= uint8_t(ReliefStyle::Count)) relief = ReliefStyle::Shaded;
    if (uint8_t(units) >= uint8_t(Units::Count)) units = Units::Aviation;
    if (uint8_t(language) >= uint8_t(Language::Count)) language = Language::English;
    timezone[sizeof timezone - 1] = 0;
    if (!timezone[0]) std::strcpy(timezone, "UTC0");
    if (refreshSec < 3) refreshSec = 3;
    if (refreshSec > 60) refreshSec = 60;
    if (volume > 100) volume = 100;
    // One thing after another, or there is no point in the earlier: the light
    // is lowered, then the display rests, then the device switches off. The
    // later one is as chosen; an earlier one that would not come first gives
    // way to the longest of its times that does, or to never.
    auto before = [](uint16_t time, uint16_t limit, const uint16_t* steps, size_t count) {
        if (!time || !limit || time < limit) return time;
        uint16_t sooner = 0;
        for (size_t i = 0; i < count; ++i) {
            if (steps[i] < limit) sooner = steps[i];
        }
        return sooner;
    };
    screenTimeoutSec = before(screenTimeoutSec, offAfterSec, kSleepSteps, sizeof kSleepSteps / sizeof kSleepSteps[0]);
    dimAfterSec = before(dimAfterSec, dimLimitSec(), kDimSteps, sizeof kDimSteps / sizeof kDimSteps[0]);
}

size_t encodeSettings(const Settings& s, uint8_t* out, size_t cap) {
    size_t n = 0;
    auto tlv8 = [&](uint8_t tag, uint8_t v) {
        if (n + 3 > cap) return false;
        out[n++] = tag;
        out[n++] = 1;
        out[n++] = v;
        return true;
    };
    auto tlv16 = [&](uint8_t tag, uint16_t v) {
        if (n + 4 > cap) return false;
        out[n++] = tag;
        out[n++] = 2;
        put16(out + n, v);
        n += 2;
        return true;
    };
    if (!tlv8(tlv::kBrightness, s.brightness)) return 0;
    if (!tlv16(tlv::kScreenTimeout, s.screenTimeoutSec)) return 0;
    if (!tlv8(tlv::kRefresh, s.refreshSec)) return 0;
    if (!tlv8(tlv::kVolume, s.volume)) return 0;
    if (!tlv8(tlv::kAlerts, uint8_t((s.alertOverhead ? 1 : 0) | (s.alertEmergency ? 2 : 0)))) return 0;
    if (!tlv8(tlv::kPhoneLink, s.phoneAlways ? 1 : 0)) return 0;
    if (!tlv16(tlv::kDimAfter, s.dimAfterSec)) return 0;
    if (!tlv16(tlv::kOffAfter, s.offAfterSec)) return 0;
    if (!tlv8(tlv::kTrails, uint8_t(s.trails))) return 0;
    if (!tlv8(tlv::kRunways, uint8_t(s.runways))) return 0;
    if (!tlv8(tlv::kRelief, uint8_t(s.relief))) return 0;
    if (!tlv8(tlv::kLanguage, uint8_t(s.language))) return 0;
    if (!tlv8(tlv::kUnits, uint8_t(s.units))) return 0;
    if (!tlv8(tlv::kFilter, uint8_t(s.filter))) return 0;
    if (!tlv8(tlv::kZoom, s.zoom)) return 0;
    {
        const size_t tzLen = std::strlen(s.timezone);
        if (n + 2 + tzLen > cap) return 0;
        out[n++] = tlv::kTimezone;
        out[n++] = uint8_t(tzLen);
        std::memcpy(out + n, s.timezone, tzLen);
        n += tzLen;
    }
    if (n + 2 > cap) return 0;
    out[n++] = tlv::kPlacesClear;
    out[n++] = 0;
    for (int i = 0; i < s.placeCount; ++i) {
        const Place& p = s.places[i];
        const size_t nameLen = utf8Fit(p.name, std::strlen(p.name), Place::kNameMax);
        if (n + 2 + 8 + nameLen > cap) return 0;
        out[n++] = tlv::kPlace;
        out[n++] = uint8_t(8 + nameLen);
        put32(out + n, uint32_t(int32_t(std::lround(p.pos.lat * 1e5))));
        put32(out + n + 4, uint32_t(int32_t(std::lround(p.pos.lon * 1e5))));
        std::memcpy(out + n + 8, p.name, nameLen);
        n += 8 + nameLen;
    }
    // After the places, so that the index can be validated against them.
    if (!tlv8(tlv::kActivePlace, s.activePlace)) return 0;
    return n;
}

bool applySettings(Settings& s, const uint8_t* data, size_t len, WifiSink* wifi) {
    size_t i = 0;
    bool ok = true;
    while (i + 2 <= len) {
        const uint8_t tag = data[i], l = data[i + 1];
        const uint8_t* v = data + i + 2;
        if (i + 2 + l > len) {
            ok = false;
            break;
        }
        switch (tag) {
            case tlv::kBrightness: if (l >= 1) s.brightness = v[0]; break;
            case tlv::kScreenTimeout: if (l >= 2) s.screenTimeoutSec = get16(v); break;
            case tlv::kRefresh: if (l >= 1) s.refreshSec = v[0]; break;
            case tlv::kVolume: if (l >= 1) s.volume = v[0]; break;
            case tlv::kPhoneLink: if (l >= 1) s.phoneAlways = v[0] != 0; break;
            case tlv::kDimAfter:  // one byte until it could be longer than four minutes: settings saved then still load
                if (l >= 2) s.dimAfterSec = get16(v);
                else if (l == 1) s.dimAfterSec = v[0];
                break;
            case tlv::kOffAfter: if (l >= 2) s.offAfterSec = get16(v); break;
            case tlv::kTrails: if (l >= 1) s.trails = Trails(v[0]); break;
            case tlv::kRunways: if (l >= 1) s.runways = Runways(v[0]); break;
            case tlv::kRelief: if (l >= 1) s.relief = ReliefStyle(v[0]); break;
            case tlv::kLanguage: if (l >= 1) s.language = Language(v[0]); break;
            case tlv::kAlerts:
                if (l >= 1) {
                    s.alertOverhead = v[0] & 1;
                    s.alertEmergency = v[0] & 2;
                }
                break;
            case tlv::kUnits: if (l >= 1) s.units = Units(v[0]); break;
            case tlv::kFilter: if (l >= 1) s.filter = Filter(v[0]); break;
            case tlv::kZoom: if (l >= 1) s.zoom = v[0]; break;
            case tlv::kActivePlace: if (l >= 1) s.activePlace = v[0]; break;
            case tlv::kTimezone:
                if (l >= 1 && l < sizeof s.timezone) {
                    std::memcpy(s.timezone, v, l);
                    s.timezone[l] = 0;
                }
                break;
            case tlv::kPlacesClear: s.placeCount = 0; break;
            case tlv::kPlace:
                if (l >= 9 && s.placeCount < Settings::kMaxPlaces) {
                    Place& p = s.places[s.placeCount++];
                    p.pos.lat = int32_t(get32(v)) / 1e5;
                    p.pos.lon = int32_t(get32(v + 4)) / 1e5;
                    const size_t nameLen = utf8Fit(reinterpret_cast<const char*>(v + 8), l - 8, Place::kNameMax);
                    std::memcpy(p.name, v + 8, nameLen);
                    p.name[nameLen] = 0;
                }
                break;
            case tlv::kWifiClear:
                if (wifi) wifi->wifiClear();
                break;
            case tlv::kWifiAdd:
                if (wifi && l >= 2 && size_t(v[0]) + 1 <= l && v[0] >= 1 && v[0] <= 32) {
                    char ssid[33], pass[65];
                    const size_t ssidLen = v[0];
                    const size_t passLen = std::min<size_t>(l - 1 - ssidLen, 64);
                    std::memcpy(ssid, v + 1, ssidLen);
                    ssid[ssidLen] = 0;
                    std::memcpy(pass, v + 1 + ssidLen, passLen);
                    pass[passLen] = 0;
                    wifi->wifiAdd(ssid, pass);
                }
                break;
            case tlv::kWifiRemove:
                if (wifi && l >= 1 && l <= 32) {
                    char ssid[33];
                    std::memcpy(ssid, v, l);
                    ssid[l] = 0;
                    wifi->wifiRemove(ssid);
                }
                break;
            default: break;  // unknown tag: ignore
        }
        i += 2 + l;
    }
    if (i != len) ok = false;
    s.sanitize();
    return ok;
}

}  // namespace pr
