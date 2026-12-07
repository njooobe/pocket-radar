// Wi-Fi station that always tries to be on the strongest known network.
#include <cstring>
#include <mutex>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "net/net.h"

namespace net {

namespace {

constexpr char TAG[] = "wifi";
constexpr EventBits_t kGotIp = BIT0, kLost = BIT1, kReload = BIT2;

EventGroupHandle_t s_events;
std::mutex s_mutex;
storage::WifiEntry s_known[storage::kMaxWifi];
int s_knownCount = 0;
WifiState s_state;
volatile bool s_paused = false;  // radio switched off from the console, for tests
volatile bool s_away = false;    // for tests: scan as usual, but find no known network (as away from home)
volatile WifiSleep s_sleep = WifiSleep::Deep;
volatile bool s_wide = true;  // a double-width channel is allowed, when the router offers one
volatile uint8_t s_listen = 3;  // in deep sleep: one beacon in three is listened to

// The receiver sleeps between beacons; deep sleep listens to one in three (about
// three times a second): what comes from outside waits a third of a second at
// most, and we only ever ask.
void applySleep() {
    esp_wifi_set_ps(s_sleep == WifiSleep::Deep    ? WIFI_PS_MAX_MODEM
                    : s_sleep == WifiSleep::Light ? WIFI_PS_MIN_MODEM
                                                  : WIFI_PS_NONE);
}

// Agreed with the router when joining: set before connecting.
void applyWidth() { esp_wifi_set_bandwidth(WIFI_IF_STA, s_wide ? WIFI_BW_HT40 : WIFI_BW_HT20); }

// How often to look for a known network when none is around. Every scan keeps
// the radio on for a couple of seconds and takes it away from Bluetooth, which
// away from home is what carries the aircraft: often at first (the router may
// just be restarting), then every three minutes.
constexpr int kFirstRetrySec = 2;
constexpr int kLastRetrySec = 180;
// A network that hides its name answers only when asked by name: one more scan
// for each saved network. Done in the first two rounds, then one round in four.
constexpr int kHiddenEveryRounds = 4;

void onEvent(void*, esp_event_base_t base, int32_t id, void* data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const auto* event = static_cast<wifi_event_sta_disconnected_t*>(data);
        bool wasConnected;
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            wasConnected = s_state.connected;
            s_state.connected = false;
            s_state.ip[0] = 0;
        }
        // The reason is the only clue to why a network that worked stopped working.
        // A first refusal right after a restart is the router still holding the
        // connection from before: the next try goes through, not worth a warning.
        static int failures = 0;
        failures = wasConnected ? 0 : failures + 1;
        if (wasConnected || failures > 1) {
            ESP_LOGW(TAG, "%s (reason %d, %d dBm)", wasConnected ? "connection lost" : "not joined", int(event->reason),
                     int(event->rssi));
        } else {
            ESP_LOGI(TAG, "not joined at the first try (reason %d, %d dBm)", int(event->reason), int(event->rssi));
        }
        xEventGroupSetBits(s_events, kLost);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const auto* event = static_cast<ip_event_got_ip_t*>(data);
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            s_state.connected = true;
            s_state.connecting = false;
            ++s_state.joins;
            snprintf(s_state.ip, sizeof s_state.ip, IPSTR, IP2STR(&event->ip_info.ip));
        }
        ESP_LOGI(TAG, "connected, address %s", s_state.ip);
        xEventGroupSetBits(s_events, kGotIp);
    }
}

void setConnecting(bool on) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_state.connecting = on;
}

// One access point: which saved network it belongs to and where to find it.
struct Target {
    int known = -1;       // index in the list of saved networks
    uint8_t bssid[6] = {};
    uint8_t channel = 0;
    int8_t rssi = -127;
};

// The access point that worked last time, kept across restarts: going straight
// to its channel saves the two full scans, about ten seconds at power-on.
struct Hint {
    char ssid[33];
    uint8_t bssid[6];
    uint8_t channel;
};
constexpr char kHintKey[] = "wifihint";

// One scan; `ssid` limits it to one network name (nullptr = every network).
// Updates `best` with the strongest access point of a known network.
void scanInto(Target& best, const storage::WifiEntry* known, int count, const char* ssid) {
    wifi_scan_config_t scan = {};
    scan.ssid = reinterpret_cast<uint8_t*>(const_cast<char*>(ssid));
    scan.show_hidden = ssid != nullptr;
    if (esp_wifi_scan_start(&scan, true) != ESP_OK) return;
    uint16_t found = 24;
    static wifi_ap_record_t records[24];  // only this task scans
    if (esp_wifi_scan_get_ap_records(&found, records) != ESP_OK) return;
    for (int i = 0; i < found; ++i) {
        // A hidden network answers a directed scan with an empty name.
        const char* name = reinterpret_cast<const char*>(records[i].ssid);
        for (int k = 0; k < count; ++k) {
            const bool match = !strcmp(name, known[k].ssid) || (ssid && !name[0] && !strcmp(ssid, known[k].ssid));
            if (match && records[i].rssi > best.rssi) {
                best.known = k;
                best.rssi = records[i].rssi;
                best.channel = records[i].primary;
                memcpy(best.bssid, records[i].bssid, sizeof best.bssid);
            }
        }
    }
}

// Scans and returns the strongest access point of a known network (known < 0 if none).
Target strongestKnown(const storage::WifiEntry* known, int count, bool alsoHidden) {
    Target best;
    scanInto(best, known, count, nullptr);
    // The general scan keeps the 24 strongest networks only and cannot see the
    // hidden ones: where it finds nothing, ask for each known network by name.
    for (int k = 0; alsoHidden && k < count && best.known < 0; ++k) scanInto(best, known, count, known[k].ssid);
    if (s_away) best.known = -1;
    return best;
}

// Joins one access point and waits for an address. Returns true when connected.
bool join(const storage::WifiEntry& net, const Target& t, uint32_t timeoutMs) {
    wifi_config_t cfg = {};
    strlcpy(reinterpret_cast<char*>(cfg.sta.ssid), net.ssid, sizeof cfg.sta.ssid);
    strlcpy(reinterpret_cast<char*>(cfg.sta.password), net.password, sizeof cfg.sta.password);
    cfg.sta.threshold.authmode = net.password[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    cfg.sta.scan_method = WIFI_FAST_SCAN;  // we already know where it is
    cfg.sta.channel = t.channel;
    cfg.sta.bssid_set = true;
    cfg.sta.listen_interval = s_listen;  // with the power saving below: wake for one beacon in three
    memcpy(cfg.sta.bssid, t.bssid, sizeof cfg.sta.bssid);
    esp_wifi_set_config(WIFI_IF_STA, &cfg);
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        strlcpy(s_state.ssid, net.ssid, sizeof s_state.ssid);
        s_state.rssi = t.rssi;
    }
    xEventGroupClearBits(s_events, kGotIp | kLost);
    esp_wifi_connect();
    const EventBits_t bits = xEventGroupWaitBits(s_events, kGotIp | kLost, pdTRUE, pdFALSE, pdMS_TO_TICKS(timeoutMs));
    if (bits & kGotIp) return true;
    esp_wifi_disconnect();
    return false;
}

void task(void*) {
    int backoffSec = kFirstRetrySec;
    int round = 0;  // scans since a network was last joined
    Hint hint = {};
    bool hintValid = storage::loadBlob(kHintKey, &hint, sizeof hint) && hint.channel >= 1 && hint.channel <= 14;
    hint.ssid[sizeof hint.ssid - 1] = 0;
    bool tryHint = hintValid;  // once per loss of connection
    for (;;) {
        if (wifiState().connected) {
            const EventBits_t bits = xEventGroupWaitBits(s_events, kLost | kReload, pdTRUE, pdFALSE, portMAX_DELAY);
            if ((bits & kReload) && !(bits & kLost)) {
                // The list changed: leave only if the current network was removed.
                std::lock_guard<std::mutex> lock(s_mutex);
                bool stillKnown = false;
                for (int k = 0; k < s_knownCount; ++k) stillKnown |= !strcmp(s_known[k].ssid, s_state.ssid);
                if (!stillKnown) esp_wifi_disconnect();
            }
            tryHint = hintValid;
            continue;
        }

        if (s_paused) {
            setConnecting(false);
            xEventGroupWaitBits(s_events, kReload, pdTRUE, pdFALSE, pdMS_TO_TICKS(5000));
            continue;
        }
        storage::WifiEntry known[storage::kMaxWifi];
        int count;
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            count = s_knownCount;
            memcpy(known, s_known, sizeof known);
        }
        if (count == 0) {
            setConnecting(false);
            xEventGroupWaitBits(s_events, kReload, pdTRUE, pdFALSE, pdMS_TO_TICKS(5000));
            continue;
        }

        setConnecting(true);
        if (tryHint && !s_away) {
            tryHint = false;
            Target t;
            for (int k = 0; k < count; ++k) {
                if (!strcmp(known[k].ssid, hint.ssid)) t.known = k;
            }
            if (t.known >= 0) {
                t.channel = hint.channel;
                memcpy(t.bssid, hint.bssid, sizeof t.bssid);
                ESP_LOGI(TAG, "joining \"%s\" where it was last time (channel %d)", hint.ssid, hint.channel);
                // Twice: an access point that still remembers us from before a
                // sudden restart often refuses the first knock and takes the second,
                // and a second knock costs a tenth of a second against five for a scan.
                if (join(known[t.known], t, 8000) || join(known[t.known], t, 8000)) {
                    backoffSec = kFirstRetrySec;
                    round = 0;
                    continue;
                }
                ESP_LOGI(TAG, "not there any more: scanning");
            }
        }

        const Target t = strongestKnown(known, count, round < 2 || round % kHiddenEveryRounds == 0);
        ++round;
        if (t.known < 0) {
            ESP_LOGI(TAG, "no known network in range, retrying in %d s", backoffSec);
        } else {
            ESP_LOGI(TAG, "joining \"%s\" (%d dBm, channel %d)", known[t.known].ssid, t.rssi, t.channel);
            if (join(known[t.known], t, 20000)) {
                backoffSec = kFirstRetrySec;
                round = 0;
                Hint now = {};
                strlcpy(now.ssid, known[t.known].ssid, sizeof now.ssid);
                memcpy(now.bssid, t.bssid, sizeof now.bssid);
                now.channel = t.channel;
                if (!hintValid || memcmp(&now, &hint, sizeof now) != 0) {
                    hint = now;
                    hintValid = true;
                    storage::saveBlob(kHintKey, &hint, sizeof hint);
                }
                continue;
            }
            ESP_LOGW(TAG, "could not join \"%s\", retrying in %d s", known[t.known].ssid, backoffSec);
        }
        xEventGroupWaitBits(s_events, kReload, pdTRUE, pdFALSE, pdMS_TO_TICKS(backoffSec * 1000));
        // With no known network around, look again less and less often.
        if (backoffSec < kLastRetrySec) backoffSec = backoffSec * 2 > kLastRetrySec ? kLastRetrySec : backoffSec * 2;
    }
}

}  // namespace

void wifiInit() {
    s_events = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, onEvent, nullptr, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, onEvent, nullptr, nullptr));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));  // credentials live in our own NVS record
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    applyWidth();
    ESP_ERROR_CHECK(esp_wifi_start());
    applySleep();
    xTaskCreate(task, "wifi", 6144, nullptr, 5, nullptr);  // room for the NVS write of the hint
}

void wifiPause(bool paused) {
    if (paused == s_paused) return;
    s_paused = paused;
    if (paused) {
        esp_wifi_disconnect();
        esp_wifi_stop();
    } else {
        applyWidth();
        esp_wifi_start();
        applySleep();
    }
    xEventGroupSetBits(s_events, kReload);
}

void wifiPretendAway(bool away) {
    if (away == s_away) return;
    s_away = away;
    if (away) esp_wifi_disconnect();
    xEventGroupSetBits(s_events, kReload);  // look again now
}

void wifiSetSleep(WifiSleep sleep) {
    s_sleep = sleep;
    applySleep();
}

WifiSleep wifiSleep() { return s_sleep; }

void wifiSetWide(bool wide) {
    s_wide = wide;
    applyWidth();
    if (wifiState().connected) esp_wifi_disconnect();  // rejoin, to agree on the new width
}

void wifiSetListen(int beacons) {
    s_listen = uint8_t(beacons < 1 ? 1 : beacons > 20 ? 20 : beacons);
    if (wifiState().connected) esp_wifi_disconnect();  // rejoin, to tell the router
}

int wifiListen() { return s_listen; }

void wifiSetNetworks(const storage::WifiEntry* list, int count) {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_knownCount = count > storage::kMaxWifi ? storage::kMaxWifi : count;
        for (int i = 0; i < s_knownCount; ++i) s_known[i] = list[i];
    }
    if (s_events) xEventGroupSetBits(s_events, kReload);
}

WifiState wifiState() {
    WifiState state;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        state = s_state;
    }
    // The strength noted when joining gets old, and a join without a scan has none.
    wifi_ap_record_t ap;
    if (state.connected && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        state.rssi = ap.rssi;
        state.channel = ap.primary;
        wifi_bandwidth_t bw;
        state.wide = ap.second != WIFI_SECOND_CHAN_NONE && esp_wifi_get_bandwidth(WIFI_IF_STA, &bw) == ESP_OK &&
                     bw == WIFI_BW_HT40;
    }
    return state;
}

}  // namespace net
