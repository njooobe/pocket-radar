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

void onEvent(void*, esp_event_base_t base, int32_t id, void* data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            s_state.connected = false;
            s_state.ip[0] = 0;
        }
        xEventGroupSetBits(s_events, kLost);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const auto* event = static_cast<ip_event_got_ip_t*>(data);
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            s_state.connected = true;
            s_state.connecting = false;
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

// Scans and returns the index of the strongest known network, or -1.
int strongestKnown(const storage::WifiEntry* known, int count, int8_t& rssi) {
    wifi_scan_config_t scan = {};
    if (esp_wifi_scan_start(&scan, true) != ESP_OK) return -1;
    uint16_t found = 24;
    static wifi_ap_record_t records[24];
    if (esp_wifi_scan_get_ap_records(&found, records) != ESP_OK) return -1;
    int best = -1;
    rssi = -127;
    for (int i = 0; i < found; ++i) {
        for (int k = 0; k < count; ++k) {
            if (!strcmp(reinterpret_cast<const char*>(records[i].ssid), known[k].ssid) &&
                records[i].rssi > rssi) {
                best = k;
                rssi = records[i].rssi;
            }
        }
    }
    return best;
}

void task(void*) {
    int backoffSec = 2;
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
        int8_t rssi = 0;
        const int pick = strongestKnown(known, count, rssi);
        if (pick < 0) {
            ESP_LOGI(TAG, "no known network in range, retrying in %d s", backoffSec);
        } else {
            wifi_config_t cfg = {};
            strlcpy(reinterpret_cast<char*>(cfg.sta.ssid), known[pick].ssid, sizeof cfg.sta.ssid);
            strlcpy(reinterpret_cast<char*>(cfg.sta.password), known[pick].password, sizeof cfg.sta.password);
            cfg.sta.threshold.authmode = known[pick].password[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
            cfg.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
            cfg.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
            esp_wifi_set_config(WIFI_IF_STA, &cfg);
            {
                std::lock_guard<std::mutex> lock(s_mutex);
                strlcpy(s_state.ssid, known[pick].ssid, sizeof s_state.ssid);
                s_state.rssi = rssi;
            }
            ESP_LOGI(TAG, "joining \"%s\" (%d dBm)", known[pick].ssid, rssi);
            xEventGroupClearBits(s_events, kGotIp | kLost);
            esp_wifi_connect();
            const EventBits_t bits = xEventGroupWaitBits(s_events, kGotIp | kLost, pdTRUE, pdFALSE, pdMS_TO_TICKS(20000));
            if (bits & kGotIp) {
                backoffSec = 2;
                continue;
            }
            ESP_LOGW(TAG, "could not join \"%s\", retrying in %d s", known[pick].ssid, backoffSec);
            esp_wifi_disconnect();
        }
        xEventGroupWaitBits(s_events, kReload, pdTRUE, pdFALSE, pdMS_TO_TICKS(backoffSec * 1000));
        if (backoffSec < 30) backoffSec *= 2;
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
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    xTaskCreate(task, "wifi", 4096, nullptr, 5, nullptr);
}

void wifiSetNetworks(const storage::WifiEntry* list, int count) {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_knownCount = count > storage::kMaxWifi ? storage::kMaxWifi : count;
        for (int i = 0; i < s_knownCount; ++i) s_known[i] = list[i];
    }
    if (s_events) xEventGroupSetBits(s_events, kReload);
}

WifiState wifiState() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_state;
}

}  // namespace net
