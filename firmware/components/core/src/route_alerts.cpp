#include "pr/route_alerts.h"

#include <algorithm>
#include <cstring>

namespace pr {

namespace {

// An IATA code as the rules keep it: three capitals or digits, or nothing.
void tidyCode(char* code) {
    char out[4] = {};
    int n = 0;
    for (int i = 0; i < 3 && code[i]; ++i) {
        char ch = code[i];
        if (ch >= 'a' && ch <= 'z') ch = char(ch - 32);
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9'))) {
            n = 0;
            break;
        }
        out[n++] = ch;
    }
    if (n != 3) n = 0;
    out[n] = 0;
    std::memcpy(code, out, sizeof out);
}

// At most kLabelChars characters of UTF-8, never half of one.
void tidyLabel(char* label) {
    label[RouteRule::kLabelBytes] = 0;
    size_t chars = 0, i = 0;
    for (; label[i]; ++i) {
        const bool continuation = (static_cast<unsigned char>(label[i]) & 0xC0) == 0x80;
        if (!continuation && chars++ == RouteRule::kLabelChars) break;
    }
    // A character cut short at the end of the buffer goes too.
    size_t end = i;
    if (end > 0) {
        size_t start = end;
        while (start > 0 && (static_cast<unsigned char>(label[start - 1]) & 0xC0) == 0x80) --start;
        if (start > 0) {
            const unsigned char lead = static_cast<unsigned char>(label[start - 1]);
            const size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
            if (need > 1 && end - (start - 1) < need) end = start - 1;
        }
    }
    label[end] = 0;
}

void putField(uint8_t* out, const char* s, size_t field) {
    const size_t n = std::min(std::strlen(s), field);
    std::memcpy(out, s, n);
    std::memset(out + n, 0, field - n);
}

void getField(const uint8_t* in, char* out, size_t field) {
    std::memcpy(out, in, field);
    out[field] = 0;
}

}  // namespace

void RouteAlerts::setDefaults() {
    *this = RouteAlerts();
    count = 1;
    RouteRule& bzz = rules[0];
    bzz.kind = RouteRule::Kind::City;
    std::strcpy(bzz.from, "CTA");
    bzz.icon = AlertIcon::Fly;
    std::strcpy(bzz.label, "BZZ");
}

void RouteAlerts::sanitize() {
    if (count > kMaxRules) count = kMaxRules;
    int kept = 0;
    for (int i = 0; i < count; ++i) {
        RouteRule r = rules[i];
        if (uint8_t(r.kind) >= uint8_t(RouteRule::Kind::Count)) r.kind = RouteRule::Kind::City;
        if (uint8_t(r.icon) >= uint8_t(AlertIcon::Count)) r.icon = AlertIcon::Fly;
        r.from[3] = r.to[3] = 0;
        tidyCode(r.from);
        tidyCode(r.to);
        if (r.kind == RouteRule::Kind::City) r.to[0] = 0;
        tidyLabel(r.label);
        // A rule without its airports would announce nothing: it is not kept.
        if (!r.from[0] || (r.kind == RouteRule::Kind::Route && !r.to[0])) continue;
        rules[kept++] = r;
    }
    for (int i = kept; i < kMaxRules; ++i) rules[i] = RouteRule();
    count = uint8_t(kept);
}

bool ruleMatches(const RouteRule& rule, const Route& route, const LatLon& aircraft) {
    if (route.state != Route::State::Known || !route.hasAirports) return false;
    if (!routePlausible(route.fromPos, route.toPos, aircraft)) return false;
    if (!rule.from[0]) return false;
    if (rule.kind == RouteRule::Kind::City) {
        return !std::strcmp(route.from, rule.from) || !std::strcmp(route.to, rule.from);
    }
    return rule.to[0] && !std::strcmp(route.from, rule.from) && !std::strcmp(route.to, rule.to);
}

size_t encodeRouteAlerts(const RouteAlerts& a, uint8_t* out, size_t cap) {
    const int count = std::min<int>(a.count, RouteAlerts::kMaxRules);
    const size_t size = 2 + size_t(count) * kRouteRuleBytes;
    if (size > cap) return 0;
    out[0] = a.enabled ? 1 : 0;
    out[1] = uint8_t(count);
    uint8_t* p = out + 2;
    for (int i = 0; i < count; ++i, p += kRouteRuleBytes) {
        const RouteRule& r = a.rules[i];
        p[0] = uint8_t(r.kind);
        putField(p + 1, r.from, 4);
        putField(p + 5, r.to, 4);
        p[9] = uint8_t(r.icon);
        putField(p + 10, r.label, RouteRule::kLabelBytes);
    }
    return size;
}

bool decodeRouteAlerts(const uint8_t* data, size_t len, RouteAlerts& out) {
    if (len < 2) return false;
    RouteAlerts a;
    a.enabled = data[0] & 1;
    const size_t fit = (len - 2) / kRouteRuleBytes;
    a.count = uint8_t(std::min<size_t>({size_t(data[1]), fit, size_t(RouteAlerts::kMaxRules)}));
    const uint8_t* p = data + 2;
    for (int i = 0; i < a.count; ++i, p += kRouteRuleBytes) {
        RouteRule& r = a.rules[i];
        r.kind = RouteRule::Kind(p[0]);
        getField(p + 1, r.from, 3);  // the fourth byte of a code is padding
        getField(p + 5, r.to, 3);
        r.icon = AlertIcon(p[9]);
        getField(p + 10, r.label, RouteRule::kLabelBytes);
    }
    a.sanitize();
    out = a;
    return true;
}

// ------------------------------------------------------------------ pace ----

void RouteLookupPace::tooMany(uint32_t waitSec, uint32_t nowMs) {
    uint32_t s = waitSec ? waitSec : kRestWhenNotSaidSec;
    if (s > kRestMaxSec) s = kRestMaxSec;
    resting_ = true;
    restUntilMs_ = nowMs + s * 1000u;
}

uint32_t RouteLookupPace::restingSec(uint32_t nowMs) const {
    if (!resting_) return 0;
    const int32_t left = int32_t(restUntilMs_ - nowMs);
    return left > 0 ? uint32_t((left + 999) / 1000) : 0;
}

// ----------------------------------------------------------------- watch ----

RouteAlertWatch::Seen* RouteAlertWatch::seen(uint32_t hex, uint32_t nowMs) {
    Seen* slot = nullptr;
    for (Seen& s : seen_) {
        if (s.hex == hex) return &s;
        if (!slot && !s.hex) slot = &s;
    }
    if (!slot) {  // all taken: the one out of the radius the longest
        slot = &seen_[0];
        for (Seen& s : seen_) {
            if (nowMs - s.lastInsideMs > nowMs - slot->lastInsideMs) slot = &s;
        }
    }
    *slot = Seen();
    slot->hex = hex;
    return slot;
}

void RouteAlertWatch::push(const RouteRule& rule) {
    if (queued_ >= kQueue) return;  // the screen has enough waiting
    Note& n = queue_[queued_++];
    n.icon = rule.icon;
    std::memcpy(n.label, rule.label, sizeof n.label);
}

void RouteAlertWatch::dismiss() {
    if (queued_ == 0) return;
    for (int i = 1; i < queued_; ++i) queue_[i - 1] = queue_[i];
    --queued_;
}

bool RouteAlertWatch::look(const RouteAlerts& alerts, const Traffic& traffic, RouteCache& routes, const LatLon& here,
                           double radiusKm, uint32_t nowMs, AskFn ask, void* ctx) {
    // Out of the radius long enough: the next passage is a new one.
    for (Seen& s : seen_) {
        if (s.hex && nowMs - s.lastInsideMs >= kRearmMs) s = Seen();
    }
    if (!alerts.active()) return false;

    // The aircraft in flight within the radius, nearest first.
    struct Near {
        int index;
        float km;
    };
    Near near[kMemory];
    int n = 0;
    for (int i = 0; i < traffic.count(); ++i) {
        const Aircraft& a = traffic.at(i);
        if (a.onGround || !a.callsign[0]) continue;
        const float km = float(distanceKm(here, a.pos));
        if (km > radiusKm) continue;
        if (n < kMemory) {
            near[n++] = {i, km};
        } else {  // more than can be followed: keep the nearest
            Near* far = std::max_element(near, near + n, [](const Near& x, const Near& y) { return x.km < y.km; });
            if (km < far->km) *far = {i, km};
        }
    }
    std::sort(near, near + n, [](const Near& x, const Near& y) { return x.km < y.km; });

    bool added = false;
    for (int k = 0; k < n; ++k) {
        const Aircraft& a = traffic.at(near[k].index);
        Seen* s = seen(a.hex, nowMs);
        s->lastInsideMs = nowMs;
        if (s->announced) continue;
        const Route* r = routes.find(a.callsign);
        if (r && r->state == Route::State::Known) {
            for (int i = 0; i < alerts.count; ++i) {
                if (ruleMatches(alerts.rules[i], *r, a.pos)) {
                    push(alerts.rules[i]);
                    s->announced = true;
                    added = true;
                    break;
                }
            }
            continue;
        }
        // Unknown to the service, or already being looked up for the flight's page.
        if (r && (r->state == Route::State::NotFound || r->state == Route::State::Pending)) continue;
        if (!s->asked || nowMs - s->askedMs >= kAskAgainMs) {
            s->asked = true;
            s->askedMs = nowMs;
            if (ask) ask(ctx, a.callsign);
        }
    }
    return added;
}

}  // namespace pr
