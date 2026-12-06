#include "pr/traffic.h"

#include "pr/strings.h"

#include <cstdio>
#include <cstring>

namespace pr {

uint8_t Aircraft::emergencyOf(const char* squawk) {
    if (!std::strcmp(squawk, "7500")) return 1;
    if (!std::strcmp(squawk, "7600")) return 2;
    if (!std::strcmp(squawk, "7700")) return 3;
    return 0;
}

const char* Aircraft::squawkOf(uint8_t emergency) {
    static const char* const kCodes[] = {"", "7500", "7600", "7700"};
    return kCodes[emergency < 4 ? emergency : 0];
}

const char* Aircraft::label(char* buf, int cap) const {
    if (callsign[0]) return callsign;
    if (reg[0]) return reg;
    std::snprintf(buf, size_t(cap), "%06X", unsigned(hex & 0xFFFFFF));
    return buf;
}

void Traffic::clear() {
    n_ = 0;
    ++generation_;
}

int Traffic::indexOf(uint32_t hex) const {
    for (int i = 0; i < n_; ++i) {
        if (items_[i].hex == hex) return i;
    }
    return -1;
}

const Aircraft* Traffic::find(uint32_t hex) const {
    const int i = indexOf(hex);
    return i < 0 ? nullptr : &items_[i];
}

void Traffic::beginSnapshot() {
    for (int i = 0; i < n_; ++i) seen_[i] = false;
}

void Traffic::add(const Aircraft& report, float ageSec) {
    int i = indexOf(report.hex);
    if (i < 0) {
        if (n_ >= kMax) return;
        i = n_++;
    }
    Aircraft& a = items_[i];
    a = report;
    a.coastSec = 0;
    seen_[i] = true;
    // The report is already `ageSec` old: bring it to the present.
    if (ageSec > 0 && ageSec < 30 && a.hasTrack && !a.onGround && a.gsKt > 0) {
        a.pos = pr::advance(a.pos, a.trackDeg, double(a.gsKt) * kKmPerNm * ageSec / 3600.0);
    }
}

void Traffic::endSnapshot() {
    int w = 0;
    for (int r = 0; r < n_; ++r) {
        if (!seen_[r]) continue;
        if (w != r) items_[w] = items_[r];
        ++w;
    }
    n_ = w;
    ++generation_;
}

void Traffic::advance(float dtSec) {
    if (dtSec <= 0) return;
    for (int i = 0; i < n_; ++i) {
        Aircraft& a = items_[i];
        if (a.coastSec >= kMaxCoastSec) continue;
        a.coastSec += dtSec;
        if (!a.hasTrack || a.gsKt <= 0) continue;
        a.pos = pr::advance(a.pos, a.trackDeg, double(a.gsKt) * kKmPerNm * dtSec / 3600.0);
        if (!a.onGround) a.altFt += int32_t(float(a.vrateFpm) * dtSec / 60.0f);
    }
}

// ------------------------------------------------------------- routes ------

Route* RouteCache::slot(const char* callsign, bool create) {
    Route* oldest = &items_[0];
    for (Route& r : items_) {
        if (r.state != Route::State::Unknown && std::strncmp(r.callsign, callsign, 8) == 0) {
            r.stamp = ++clock_;
            return &r;
        }
        if (r.stamp < oldest->stamp) oldest = &r;
    }
    if (!create) return nullptr;
    *oldest = Route();
    std::strncpy(oldest->callsign, callsign, 8);
    oldest->stamp = ++clock_;
    return oldest;
}

const Route* RouteCache::find(const char* callsign) {
    if (!callsign || !callsign[0]) return nullptr;
    return slot(callsign, false);
}

bool RouteCache::markPending(const char* callsign, uint32_t nowMs) {
    if (!callsign || !callsign[0]) return false;
    if (slot(callsign, false)) return false;
    Route* r = slot(callsign, true);
    r->state = Route::State::Pending;
    r->askedAtMs = nowMs;
    return true;
}

void RouteCache::expirePending(uint32_t nowMs, uint32_t timeoutMs) {
    for (Route& r : items_) {
        if (r.state == Route::State::Pending && uint32_t(nowMs - r.askedAtMs) > timeoutMs) r = Route();
    }
}

void RouteCache::put(const Route& route) {
    if (!route.callsign[0]) return;
    Route* r = slot(route.callsign, true);
    const uint32_t stamp = r->stamp;
    *r = route;
    r->stamp = stamp;
    // Kept as the service writes them, so that they follow a change of language.
    trimCityName(r->fromName, sizeof r->fromName);
    trimCityName(r->toName, sizeof r->toName);
}

void RouteCache::forget(const char* callsign) {
    if (!callsign || !callsign[0]) return;
    if (Route* r = slot(callsign, false)) *r = Route();
}

}  // namespace pr
