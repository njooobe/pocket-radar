// Aircraft positions from the open ADS-B networks, routes from adsbdb.
// To add a provider, add a line to kProviders: they all speak the same format.
// Which one is asked, and when one is left alone: pr/providers.h.
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>

#include "esp_log.h"
#include "esp_timer.h"
#include "net/net.h"
#include "pr/adsb_json.h"
#include "pr/providers.h"

namespace net {

namespace {

constexpr char TAG[] = "adsb";

struct Provider {
    const char* name;
    const char* urlFormat;  // lat, lon, radius in nautical miles
};
// In order of preference. adsb.fi: for personal, non-commercial use, one
// request a second at most. adsb.lol: 500 requests a day to an address without
// a key (seen in its answers, December 2026): at one request every 8 seconds
// that is an hour, so it is the reserve.
const Provider kProviders[] = {
    {"adsb.fi", "https://opendata.adsb.fi/api/v3/lat/%.4f/lon/%.4f/dist/%d"},
    {"adsb.lol", "https://api.adsb.lol/v2/point/%.4f/%.4f/%d"},
};
constexpr int kProviderCount = sizeof(kProviders) / sizeof(kProviders[0]);
static_assert(kProviderCount <= pr::ProviderChoice::kMax, "more providers than the choice keeps");
constexpr int kMaxRadiusNm = 250;  // limit of the services

// The widest view over busy airspace is over 600 aircraft at about 500 bytes
// each (measured: 310 KB around New York on an evening); leave room for the peaks.
constexpr size_t kTrafficBodyCap = 1536 * 1024;
constexpr size_t kRouteBodyCap = 16 * 1024;

HttpSession s_traffic[kProviderCount] = {HttpSession(kTrafficBodyCap), HttpSession(kTrafficBodyCap)};
HttpSession s_routes(kRouteBodyCap);

std::mutex s_lock;  // the choice is read by the console too
pr::ProviderChoice s_choice(kProviderCount);
int s_lastAsked = -1;
bool s_nobodyLogged = false;
bool s_pretendDown[kProviderCount] = {};

uint64_t nowMs() { return uint64_t(esp_timer_get_time() / 1000); }
uint32_t nowUnix() { return clockValid() ? uint32_t(time(nullptr)) : 0; }

void collect(void* ctx, const pr::Aircraft& a, float age) {
    static_cast<std::vector<TrafficItem>*>(ctx)->push_back({a, age});
}

}  // namespace

bool fetchTraffic(const pr::LatLon& center, int radiusNm, std::vector<TrafficItem>& out) {
    out.clear();
    if (radiusNm < 1) radiusNm = 1;
    if (radiusNm > kMaxRadiusNm) radiusNm = kMaxRadiusNm;
    int p;
    {
        std::lock_guard<std::mutex> lock(s_lock);
        p = s_choice.pick(nowMs());
        if (p < 0) {
            if (!s_nobodyLogged) ESP_LOGW(TAG, "every service has asked us to wait: nobody to ask for now");
            s_nobodyLogged = true;
            return false;
        }
        s_nobodyLogged = false;
        if (s_lastAsked >= 0 && p != s_lastAsked) ESP_LOGW(TAG, "asking %s", kProviders[p].name);
        s_lastAsked = p;
    }
    const char* name = kProviders[p].name;
    char url[128];
    snprintf(url, sizeof url, kProviders[p].urlFormat, center.lat, center.lon, radiusNm);
    const char* body = "";
    size_t len = 0;
    const int status = s_pretendDown[p] ? 0 : s_traffic[p].get(url, body, len);
    bool understood = false;
    if (status == 200) {
        understood = pr::parseAircraftJson(body, len, collect, &out) >= 0;
        if (!understood) {
            ESP_LOGW(TAG, "%s: answer not understood (%u bytes)", name, unsigned(len));
            out.clear();
        }
    } else if (s_pretendDown[p]) {
        ESP_LOGW(TAG, "%s: switched off for a test", name);
    } else {
        ESP_LOGW(TAG, "%s: HTTP %d", name, status);
    }
    const uint32_t waitSec =
        status == 429 ? pr::waitFromHeaders(s_traffic[p].retryAfter(), s_traffic[p].rateLimitReset(), nowUnix()) : 0;
    std::lock_guard<std::mutex> lock(s_lock);
    s_choice.report(p, status, understood, waitSec, nowMs());
    // (A service is asked only when it is not resting: resting now means this answer sent it.)
    if (const uint32_t rest = s_choice.restingSec(p, nowMs())) {
        const unsigned min = unsigned((rest + 59) / 60);
        ESP_LOGW(TAG, "%s left alone for %u h %02u min: %s", name, min / 60, min % 60,
                 status == 429 ? (waitSec ? "too many requests, as long as it asked" : "too many requests")
                               : "three failures in a row");
    }
    return understood;
}

int adsbServices(ServiceInfo* out, int cap) {
    std::lock_guard<std::mutex> lock(s_lock);
    const uint64_t now = nowMs();
    int n = 0;
    for (int i = 0; i < kProviderCount && n < cap; ++i, ++n) {
        out[n] = {kProviders[i].name, s_choice.restingSec(i, now), s_pretendDown[i], i == s_lastAsked};
    }
    return n;
}

bool adsbPretendDown(const char* name, bool down) {
    for (int i = 0; i < kProviderCount; ++i) {
        if (!strcmp(name, kProviders[i].name)) {
            s_pretendDown[i] = down;
            return true;
        }
    }
    return false;
}

bool fetchRoute(const char* callsign, pr::Route& out) {
    out = pr::Route();
    snprintf(out.callsign, sizeof out.callsign, "%s", callsign);
    // Callsigns are letters and digits; anything else cannot be a valid lookup.
    for (const char* p = callsign; *p; ++p) {
        const bool alnum = (*p >= '0' && *p <= '9') || (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z');
        if (!alnum) {
            out.state = pr::Route::State::NotFound;
            return true;
        }
    }
    char url[96];
    snprintf(url, sizeof url, "https://api.adsbdb.com/v0/callsign/%s", callsign);
    const char* body;
    size_t len;
    const int status = s_routes.get(url, body, len);
    if (status == 404) {
        out.state = pr::Route::State::NotFound;
        return true;
    }
    if (status != 200) return false;
    return pr::parseRouteJson(body, len, out);
}

bool fetchAlertRoute(const char* callsign, pr::Route& out, bool& tooMany, uint32_t& waitSec) {
    tooMany = false;
    waitSec = 0;
    out = pr::Route();
    snprintf(out.callsign, sizeof out.callsign, "%s", callsign);
    for (const char* p = callsign; *p; ++p) {
        const bool alnum = (*p >= '0' && *p <= '9') || (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z');
        if (!alnum) {
            out.state = pr::Route::State::NotFound;
            return true;
        }
    }
    char url[96];
    snprintf(url, sizeof url, "https://api.adsbdb.com/v0/callsign/%s", callsign);
    const char* body;
    size_t len;
    const int status = s_routes.get(url, body, len);
    if (status == 404) {
        out.state = pr::Route::State::NotFound;
        return true;
    }
    if (status == 429) {
        tooMany = true;
        waitSec = pr::waitFromHeaders(s_routes.retryAfter(), s_routes.rateLimitReset(), nowUnix());
        return false;
    }
    if (status != 200) return false;
    return pr::parseRouteJson(body, len, out);
}

}  // namespace net
