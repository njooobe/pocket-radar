#include "pr/traffic.h"

#include "pr/strings.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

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
        if (trails_) trails_[i] = Trail();
    }
    Aircraft& a = items_[i];
    a = report;
    a.coastSec = 0;
    seen_[i] = true;
    // The report is already `ageSec` old: bring it to the present.
    if (ageSec > 0 && ageSec < 30 && a.hasTrack && !a.onGround && a.gsKt > 0) {
        a.pos = pr::advance(a.pos, a.trackDeg, double(a.gsKt) * kKmPerNm * ageSec / 3600.0);
    }
    record(i);
}

void Traffic::endSnapshot() {
    int w = 0;
    for (int r = 0; r < n_; ++r) {
        if (!seen_[r]) continue;
        if (w != r) {
            items_[w] = items_[r];
            if (trails_) trails_[w] = trails_[r];
        }
        ++w;
    }
    n_ = w;
    ++generation_;
}

void Traffic::advance(float dtSec) {
    if (dtSec <= 0) return;
    clockSec_ += double(dtSec);
    for (int i = 0; i < n_; ++i) {
        Aircraft& a = items_[i];
        if (a.coastSec >= kMaxCoastSec) continue;
        a.coastSec += dtSec;
        if (!a.hasTrack || a.gsKt <= 0) continue;
        a.pos = pr::advance(a.pos, a.trackDeg, double(a.gsKt) * kKmPerNm * dtSec / 3600.0);
        if (!a.onGround) a.altFt += int32_t(float(a.vrateFpm) * dtSec / 60.0f);
    }
}

// ------------------------------------------------------------- paths -------

namespace {

float turnBetween(float aDeg, float bDeg) {
    return std::fabs(std::remainder(aDeg - bDeg, 360.0f));
}

}  // namespace

// Called with the report just stored in items_[i], brought to the present.
void Traffic::record(int i) {
    if (!trails_) {
        if (trailsTried_) return;
        trailsTried_ = true;
        trails_.reset(new (std::nothrow) Trail[kMax]);
        if (!trails_) return;
    }
    const Aircraft& a = items_[i];
    Trail& t = trails_[i];
    const uint32_t nowDs = uint32_t(clockSec_ * 10.0);
    if (t.hasLatest && nowDs - t.latest.ds > uint32_t(kTrailGapSec * 10)) t = Trail();
    auto keep = [&t](const TrailPoint& p, float trackDeg) {
        t.kept[t.head] = p;
        t.head = uint8_t((t.head + 1) % kTrailPoints);
        if (t.count < kTrailPoints) ++t.count;
        t.keptTrackDeg = trackDeg;
    };
    if (t.hasLatest) {
        // The report before this one is where the path bends when the heading
        // there, or the heading now, is no longer the one of the last point
        // kept: kept too, the line bends where the aircraft did (also when it
        // turns and turns back). The first report of a path is kept as it is.
        const TrailPoint& newest = t.kept[(t.head + kTrailPoints - 1) % kTrailPoints];
        const bool turned = turnBetween(t.latestTrackDeg, t.keptTrackDeg) >= kTrailTurnDeg ||
                            (a.hasTrack && turnBetween(a.trackDeg, t.keptTrackDeg) >= kTrailTurnDeg);
        if (t.count == 0 || turned || t.latest.ds - newest.ds >= uint32_t(kTrailEverySec * 10)) {
            keep(t.latest, t.latestTrackDeg);
        }
    }
    t.latest = {float(a.pos.lat), float(a.pos.lon), nowDs};
    t.latestTrackDeg = a.trackDeg;
    t.hasLatest = true;
}

int Traffic::path(int i, TrailSample* out) const {
    const Aircraft& a = items_[i];
    int n = 0;
    out[n++] = {a.pos, 0};
    if (!trails_ || !trails_[i].hasLatest) return n;
    const Trail& t = trails_[i];
    const uint32_t nowDs = uint32_t(clockSec_ * 10.0);
    auto sample = [&](const TrailPoint& p) {
        out[n++] = {LatLon{double(p.lat), double(p.lon)}, float(nowDs - p.ds) / 10.0f};
    };
    sample(t.latest);
    for (int k = 1; k <= t.count; ++k) sample(t.kept[(t.head + kTrailPoints - k) % kTrailPoints]);
    return n;
}

int Traffic::trail(const Aircraft& a, float maxAgeSec, TrailSample* out, int cap) const {
    const int i = int(&a - items_);
    if (i < 0 || i >= n_ || cap < 1) return 0;
    TrailSample all[kTrailSamples];
    const int total = path(i, all);
    int n = 0;
    for (int k = 0; k < total && n < cap; ++k) {
        if (all[k].ageSec <= maxAgeSec) {
            out[n++] = all[k];
            continue;
        }
        // Past the limit: the stretch that crosses it is cut there.
        const TrailSample& newer = all[k - 1];  // k > 0: the first sample is the present
        const float f = (maxAgeSec - newer.ageSec) / (all[k].ageSec - newer.ageSec);
        out[n++] = {LatLon{newer.pos.lat + (all[k].pos.lat - newer.pos.lat) * double(f),
                           newer.pos.lon + wrap180(all[k].pos.lon - newer.pos.lon) * double(f)},
                    maxAgeSec};
        break;
    }
    return n;
}

bool Traffic::trailAt(const Aircraft& a, float ageSec, LatLon& out) const {
    TrailSample s[kTrailSamples];
    const int n = trail(a, ageSec, s, kTrailSamples);
    if (n < 1 || s[n - 1].ageSec < ageSec) return false;
    out = s[n - 1].pos;
    return true;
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

RouteProgress routeProgress(const Aircraft& a, const Route& r, char engineKind) {
    constexpr int kCruiseFromFt = 20000;       // above this an aircraft has the speed it will keep
    constexpr double kNearKm = 200;            // this near, the speed it has is the one that counts
    constexpr double kTurningKm = 60;          // this near, it may be flying away to line up
    constexpr double kSlowestKt = 100;
    constexpr double kJetKt = 450, kTurbopropKt = 270;
    RouteProgress p;
    p.flownKm = distanceKm(r.fromPos, a.pos);
    p.toGoKm = distanceKm(a.pos, r.toPos);
    if (a.onGround || !a.hasTrack) return p;
    const double off = std::fabs(std::remainder(bearingDeg(a.pos, r.toPos) - double(a.trackDeg), 360.0));
    if (off >= 90 && p.toGoKm >= kTurningKm) return p;
    double speedKt = 0;
    if (a.altFt >= kCruiseFromFt || p.toGoKm < kNearKm) {
        speedKt = a.gsKt;
    } else {
        speedKt = engineKind == 'J' ? kJetKt : engineKind == 'T' ? kTurbopropKt : 0;
        if (speedKt > 0 && a.gsKt > speedKt) speedKt = a.gsKt;
    }
    if (speedKt < kSlowestKt) return p;
    int minutes = int(std::lround(p.toGoKm / (speedKt * kKmPerNm) * 60.0 * 1.1 + 5.0));
    if (minutes > 20) minutes = (minutes + 2) / 5 * 5;
    p.minutesLeft = minutes;
    return p;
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
