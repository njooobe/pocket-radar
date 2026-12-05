// Decides where the aircraft come from and keeps the picture fresh.
//
// Rule: use the Wi-Fi when it works, because it costs the phone nothing;
// otherwise ask the phone, if one is connected.
#include <cmath>
#include <cstring>
#include <vector>

#include "app.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "net/net.h"

namespace app {

namespace {

constexpr char TAG[] = "sources";
constexpr int kWifiFailuresBeforePhone = 2;
constexpr uint32_t kPhoneFreshMs = 30000;  // the phone counts as a source while its data is this recent

TaskHandle_t s_task = nullptr;
QueueHandle_t s_routeQueue = nullptr;
volatile bool s_kick = false;
volatile int s_wifiFailures = 0;
volatile bool s_wifiDataOk = false;

struct RouteRequest {
    char callsign[9];
};

bool wifiUsable() {
    return net::wifiState().connected && s_wifiFailures < kWifiFailuresBeforePhone;
}

void serveRoutes() {
    RouteRequest req;
    while (xQueueReceive(s_routeQueue, &req, 0) == pdTRUE) {
        pr::Route route;
        bool answered = false;
        if (net::wifiState().connected) {
            answered = net::fetchRoute(req.callsign, route);
        } else if (blePhoneReady()) {
            bleRequestRoute(req.callsign);  // the answer arrives later, from the phone
            continue;
        }
        std::lock_guard<std::mutex> lock(state().mutex);
        if (answered) state().routes.put(route);
        else state().routes.forget(req.callsign);  // could not ask: try again at the next selection
    }
}

void fetchOnce() {
    State& st = state();
    pr::LatLon center;
    float radiusKm;
    {
        std::lock_guard<std::mutex> lock(st.mutex);
        center = st.ui->center();
        radiusKm = st.ui->queryRadiusKm();
    }
    static std::vector<net::TrafficItem> items;
    const uint32_t t0 = nowMs();
    const bool ok = net::fetchTraffic(center, int(std::ceil(radiusKm / pr::kKmPerNm)), items);
    if (!ok) {
        if (s_wifiFailures < 100) s_wifiFailures = s_wifiFailures + 1;
        s_wifiDataOk = false;
        if (s_wifiFailures == kWifiFailuresBeforePhone && blePhoneReady()) bleSendView();
        return;
    }
    const bool wasFailing = s_wifiFailures >= kWifiFailuresBeforePhone;
    s_wifiFailures = 0;
    s_wifiDataOk = true;
    {
        std::lock_guard<std::mutex> lock(st.mutex);
        st.traffic.beginSnapshot();
        for (const net::TrafficItem& it : items) st.traffic.add(it.aircraft, it.ageSec);
        st.traffic.endSnapshot();
        st.hasData = true;
        st.lastDataMs = nowMs();
        st.dataLink = pr::LinkKind::Wifi;
    }
    ESP_LOGD(TAG, "%u aircraft in %u ms", unsigned(items.size()), unsigned(nowMs() - t0));
    if (wasFailing && blePhoneReady()) bleSendView();  // the phone can stop sending
}

void task(void*) {
    uint32_t lastFetch = 0;
    bool wasConnected = false;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(250));
        serveRoutes();

        const bool connected = net::wifiState().connected;
        if (connected != wasConnected) {
            wasConnected = connected;
            s_wifiFailures = 0;
            s_wifiDataOk = false;
            if (blePhoneReady()) bleSendView();  // the phone takes over, or hands back
            if (connected) s_kick = true;
        }
        if (!connected) continue;

        bool displayOn;
        uint32_t periodMs;
        {
            std::lock_guard<std::mutex> lock(state().mutex);
            displayOn = state().ui->displayOn();
            periodMs = state().settings.refreshSec * 1000u;
        }
        if (!displayOn) continue;  // nobody is looking: save power and data
        // While the phone is feeding us, only probe the Wi-Fi now and then.
        if (s_wifiFailures >= kWifiFailuresBeforePhone && periodMs < 30000) periodMs = 30000;

        const uint32_t now = nowMs();
        if (s_kick || lastFetch == 0 || now - lastFetch >= periodMs) {
            s_kick = false;
            lastFetch = now | 1;
            fetchOnce();
        }
    }
}

}  // namespace

void sourcesInit() {
    s_routeQueue = xQueueCreate(8, sizeof(RouteRequest));
    xTaskCreatePinnedToCore(task, "sources", 8192, nullptr, 3, &s_task, 0);
}

void sourcesViewChanged() {
    s_kick = true;
    if (s_task) xTaskNotifyGive(s_task);
    if (blePhoneReady()) bleSendView();
}

void sourcesRequestRoute(const char* callsign) {
    RouteRequest req = {};
    snprintf(req.callsign, sizeof req.callsign, "%s", callsign);
    if (s_routeQueue) xQueueSend(s_routeQueue, &req, 0);
    if (s_task) xTaskNotifyGive(s_task);
}

bool sourcesWantPhoneTraffic() {
    return !wifiUsable();
}

pr::LinkKind sourcesLink() {
    if (wifiUsable() && net::wifiState().connected) return pr::LinkKind::Wifi;
    if (blePhoneReady()) return pr::LinkKind::Phone;
    return pr::LinkKind::None;
}

}  // namespace app
