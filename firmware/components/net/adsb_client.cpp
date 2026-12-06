// Aircraft positions from the open ADS-B networks, routes from adsbdb.
// To add a provider, add a line to kProviders: they all speak the same format.
#include <cstdio>
#include <cstring>

#include "esp_log.h"
#include "net/net.h"
#include "pr/adsb_json.h"

namespace net {

namespace {

constexpr char TAG[] = "adsb";

struct Provider {
    const char* name;
    const char* urlFormat;  // lat, lon, radius in nautical miles
};
const Provider kProviders[] = {
    {"adsb.lol", "https://api.adsb.lol/v2/point/%.4f/%.4f/%d"},
    {"adsb.fi", "https://opendata.adsb.fi/api/v3/lat/%.4f/lon/%.4f/dist/%d"},
};
constexpr int kProviderCount = sizeof(kProviders) / sizeof(kProviders[0]);
constexpr int kFailuresBeforeSwitch = 3;
constexpr int kMaxRadiusNm = 250;  // limit of the services

// The widest view over busy airspace is over 600 aircraft at about 500 bytes
// each (measured: 310 KB around New York on an evening); leave room for the peaks.
constexpr size_t kTrafficBodyCap = 1536 * 1024;
constexpr size_t kRouteBodyCap = 16 * 1024;

HttpSession s_traffic[kProviderCount] = {HttpSession(kTrafficBodyCap), HttpSession(kTrafficBodyCap)};
HttpSession s_routes(kRouteBodyCap);
int s_provider = 0;
int s_failures = 0;

void collect(void* ctx, const pr::Aircraft& a, float age) {
    static_cast<std::vector<TrafficItem>*>(ctx)->push_back({a, age});
}

}  // namespace

bool fetchTraffic(const pr::LatLon& center, int radiusNm, std::vector<TrafficItem>& out) {
    out.clear();
    if (radiusNm < 1) radiusNm = 1;
    if (radiusNm > kMaxRadiusNm) radiusNm = kMaxRadiusNm;
    char url[128];
    snprintf(url, sizeof url, kProviders[s_provider].urlFormat, center.lat, center.lon, radiusNm);
    const char* body;
    size_t len;
    const int status = s_traffic[s_provider].get(url, body, len);
    bool ok = status == 200;
    if (ok) {
        const int n = pr::parseAircraftJson(body, len, collect, &out);
        ok = n >= 0;
        if (!ok) {
            ESP_LOGW(TAG, "%s: answer not understood (%u bytes)", kProviders[s_provider].name, unsigned(len));
            out.clear();
        }
    } else {
        ESP_LOGW(TAG, "%s: HTTP %d", kProviders[s_provider].name, status);
    }
    // "Too many requests" is the service asking us to go away for a while:
    // no point in insisting, the other one is there for this.
    const bool sentAway = status == 429;
    if (ok) {
        s_failures = 0;
    } else if (sentAway || ++s_failures >= kFailuresBeforeSwitch) {
        s_failures = 0;
        s_provider = (s_provider + 1) % kProviderCount;
        ESP_LOGW(TAG, "switching to %s", kProviders[s_provider].name);
    }
    return ok;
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

}  // namespace net
