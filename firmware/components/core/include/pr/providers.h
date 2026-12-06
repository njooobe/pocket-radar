// Which of the open aircraft services to ask.
//
// The services are listed in order of preference, and the one asked is always
// the first that is not resting: after a pause the preferred one comes back by
// itself. A service rests
//   - for as long as it asks, when it answers 429 "too many requests" (adsb.lol
//     gives 500 requests a day to an address without a key, and says how many
//     seconds are left before the count starts again); a quarter of an hour
//     when it does not say, never more than a day;
//   - for a minute after three failures in a row (no answer, an error, an
//     answer that is not a list of aircraft): meanwhile the next one is asked.
// While every service rests, nobody is asked.
//
// The app follows the same rules (android/.../data/ProviderChoice.kt).
#pragma once

#include <cstdint>

namespace pr {

class ProviderChoice {
public:
    static constexpr int kMax = 4;
    static constexpr int kFailuresBeforeRest = 3;
    static constexpr uint32_t kRestAfterFailuresSec = 60;
    static constexpr uint32_t kRestWhenNotSaidSec = 15 * 60;
    static constexpr uint32_t kRestMinSec = 10;
    static constexpr uint32_t kRestMaxSec = 24 * 3600;

    explicit ProviderChoice(int count) : count_(count < 1 ? 1 : count > kMax ? kMax : count) {}

    // The service to ask now, or -1 while they all rest.
    int pick(uint64_t nowMs) const {
        for (int i = 0; i < count_; ++i) {
            if (nowMs >= restUntilMs_[i]) return i;
        }
        return -1;
    }

    // How the request to service `i` went. `status`: the HTTP status, 0 when
    // the service could not be reached; `understood`: a list of aircraft came
    // back; `waitSec`: how long the service asked us to stay away (0: not said).
    void report(int i, int status, bool understood, uint32_t waitSec, uint64_t nowMs) {
        if (i < 0 || i >= count_) return;
        if (status == 200 && understood) {
            failures_[i] = 0;
            return;
        }
        if (status == 429) {
            uint32_t s = waitSec ? waitSec : kRestWhenNotSaidSec;
            if (s < kRestMinSec) s = kRestMinSec;
            if (s > kRestMaxSec) s = kRestMaxSec;
            failures_[i] = 0;
            restUntilMs_[i] = nowMs + uint64_t(s) * 1000u;
            return;
        }
        if (++failures_[i] >= kFailuresBeforeRest) {
            failures_[i] = 0;
            restUntilMs_[i] = nowMs + uint64_t(kRestAfterFailuresSec) * 1000u;
        }
    }

    // Seconds service `i` still rests; 0 when it can be asked.
    uint32_t restingSec(int i, uint64_t nowMs) const {
        if (i < 0 || i >= count_ || nowMs >= restUntilMs_[i]) return 0;
        return uint32_t((restUntilMs_[i] - nowMs + 999) / 1000);
    }
    int count() const { return count_; }

private:
    int count_;
    uint8_t failures_[kMax] = {};
    uint64_t restUntilMs_[kMax] = {};
};

// The seconds to wait that an answer carries: "Retry-After: <seconds>", or
// else "X-RateLimit-Reset: <seconds>" (seconds before the limit starts again).
// A value that can only be a date in Unix time becomes the seconds from
// `nowUnix`, when the clock is known (`nowUnix` 0: it is not). 0 when nothing
// usable was said; an HTTP date in Retry-After is not read.
inline uint32_t waitFromHeaders(const char* retryAfter, const char* rateLimitReset, uint32_t nowUnix) {
    const auto seconds = [nowUnix](const char* s) -> uint32_t {
        if (!s) return 0;
        while (*s == ' ') ++s;
        if (*s < '0' || *s > '9') return 0;
        uint64_t v = 0;
        for (; *s >= '0' && *s <= '9'; ++s) {
            v = v * 10 + uint64_t(*s - '0');
            if (v > 0xFFFFFFFFull) return 0;
        }
        while (*s == ' ') ++s;
        if (*s && *s != ',' && *s != ';') return 0;  // "120", or "120, ..." with more after it
        constexpr uint64_t kSurelyADate = 1000000000ull;  // September 2001
        if (v >= kSurelyADate) return nowUnix >= kSurelyADate && v > nowUnix ? uint32_t(v - nowUnix) : 0;
        return uint32_t(v);
    };
    const uint32_t a = seconds(retryAfter);
    return a ? a : seconds(rateLimitReset);
}

}  // namespace pr
