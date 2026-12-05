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
};

// Starts the station. It keeps looking for the strongest known network and
// reconnects by itself.
void wifiInit();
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
// Returns false on a network or format error (and leaves `out` empty).
bool fetchTraffic(const pr::LatLon& center, int radiusNm, std::vector<TrafficItem>& out);
// Route of a flight by callsign. Returns false only when the lookup could not
// be done; an unknown callsign is a successful answer with state NotFound.
bool fetchRoute(const char* callsign, pr::Route& out);

// Plain HTTPS GET into a reusable buffer; keeps one connection per session.
class HttpSession {
public:
    // `bodyCap`: the largest answer accepted. The buffer is taken from the
    // external RAM at the first request.
    explicit HttpSession(size_t bodyCap) : wanted_(bodyCap) {}
    ~HttpSession();
    // Returns the HTTP status (0 on transport errors). The body is NUL-terminated.
    int get(const char* url, const char*& body, size_t& len);

private:
    void close();
    void* client_ = nullptr;
    char* buf_ = nullptr;
    size_t wanted_;
    size_t cap_ = 0, len_ = 0;
    bool overflow_ = false;
    friend struct HttpEvents;
};

}  // namespace net
