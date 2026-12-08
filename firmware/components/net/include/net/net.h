// Network side of the device: Wi-Fi, time, and the internet data sources.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "pr/geo.h"
#include "pr/traffic.h"
#include "storage/storage.h"

namespace net {

// ---- Wi-Fi -----------------------------------------------------------------

struct WifiState {
    bool connected = false;
    bool connecting = false;  // searching for, or joining, a known network
    char ssid[33] = {};
    char ip[16] = {};
    int8_t rssi = 0;
    uint8_t channel = 0;      // while connected: the router's channel (2.4 GHz, 1-14)
    bool wide = false;        // ... and whether it uses two channels at once (HT40)
    uint32_t joins = 0;       // how many times a network was joined since the start
};

// Starts the station. It keeps looking for the strongest known network and
// reconnects by itself.
void wifiInit();
// How deeply the receiver sleeps while connected. Deep (the default): it
// listens to one beacon in three. Light: to the beacons that announce traffic
// for sleeping devices (DTIM). None: it never sleeps, and draws several times
// as much.
enum class WifiSleep : uint8_t { Deep, Light, None };
void wifiSetSleep(WifiSleep sleep);
WifiSleep wifiSleep();
// Whether the station may use a double-width channel (HT40) when the router
// offers one. Changing it rejoins the network.
void wifiSetWide(bool wide);
// For tests: in deep sleep, how many beacons pass between two the receiver
// listens to (3 unless changed; not stored). Changing it joins the network
// again, since the router hears it when the device joins.
void wifiSetListen(int beacons);
int wifiListen();
// For tests: the Wi-Fi radio off, as where there is no known network (the saved ones stay).
void wifiPause(bool paused);
// For tests: the radio scans as usual but finds no known network, as away from home.
void wifiPretendAway(bool away);
void wifiSetNetworks(const storage::WifiEntry* list, int count);
WifiState wifiState();

// ---- time ------------------------------------------------------------------

void clockInit(const char* posixTz);
void clockSetTimezone(const char* posixTz);
// Used when the phone gives the time and no network time is available.
void clockSetUnix(uint32_t unixTime);
bool clockValid();

// ---- data sources ----------------------------------------------------------

struct TrafficItem {
    pr::Aircraft aircraft;
    float ageSec;
};

// Aircraft within `radiusNm` of `center`, from the open ADS-B services.
// Returns false on a network or format error, or when every service has asked
// us to wait (and leaves `out` empty). Which service is asked: pr/providers.h.
bool fetchTraffic(const pr::LatLon& center, int radiusNm, std::vector<TrafficItem>& out);

// The aircraft services, in order of preference, for the console.
struct ServiceInfo {
    const char* name;
    uint32_t restingSec;  // how long it is left alone still; 0 = it can be asked
    bool pretendDown;     // switched off for a test
    bool inUse;           // the one asked last
};
int adsbServices(ServiceInfo* out, int cap);
// For tests: a service switched off answers nothing, as if it were down.
// Returns false when there is no service by that name.
bool adsbPretendDown(const char* name, bool down);
// Route of a flight by callsign. Returns false only when the lookup could not
// be done; an unknown callsign is a successful answer with state NotFound.
bool fetchRoute(const char* callsign, pr::Route& out);
// The same, for the route alerts, which must rest when the service says it was
// asked too much: `tooMany` tells a 429, `waitSec` how long it said to wait (0:
// it did not say).
bool fetchAlertRoute(const char* callsign, pr::Route& out, bool& tooMany, uint32_t& waitSec);

// Plain HTTPS GET into a reusable buffer; keeps one connection per session.
// Answers may come compressed (gzip): they are inflated in the same buffer,
// after the compressed bytes, so the largest one accepted is a little smaller.
class HttpSession {
public:
    // `bodyCap`: the largest answer accepted. The buffer is taken from the
    // external RAM at the first request.
    explicit HttpSession(size_t bodyCap) : wanted_(bodyCap) {}
    ~HttpSession();
    // Returns the HTTP status (0 on transport errors, or when the answer is too
    // large or damaged). The body comes only with a 200, and ends with a zero.
    int get(const char* url, const char*& body, size_t& len);
    // Two headers of the last answer, "" when it had none: how long to wait
    // before asking again, after a 429.
    const char* retryAfter() const { return retryAfter_; }
    const char* rateLimitReset() const { return rateLimitReset_; }

private:
    void close();
    bool finish(const char*& body, size_t& len);
    void* client_ = nullptr;
    char* buf_ = nullptr;
    size_t wanted_;
    size_t cap_ = 0, len_ = 0;
    bool overflow_ = false;
    bool gzip_ = false;  // the answer is compressed
    char retryAfter_[16] = "";
    char rateLimitReset_[16] = "";
    friend struct HttpEvents;
};

// Downloads `url` (http or https) piece by piece: `sink` gets each piece and
// returns false to give up. `total` is the length the server announced (0 when
// it did not). Returns true when the whole body went through the sink.
// For files too large to hold in memory: a map or a firmware for the card.
bool download(const char* url, bool (*sink)(void* ctx, const uint8_t* data, size_t len), void* ctx, uint32_t& total);

}  // namespace net
