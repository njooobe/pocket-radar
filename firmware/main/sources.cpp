// Decides where the aircraft come from and keeps the picture fresh.
//
// Rule: use the Wi-Fi when it works, because it costs the phone nothing;
// otherwise ask the phone, if one is connected.
#include <algorithm>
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
QueueHandle_t s_alertRouteQueue = nullptr;  // the routes the route alerts need
pr::RouteLookupPace s_alertPace;            // only this task touches it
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
        // Same rule as for the aircraft: the Wi-Fi while it works, otherwise the phone.
        if (wifiUsable() && net::fetchRoute(req.callsign, route)) {
            std::lock_guard<std::mutex> lock(state().mutex);
            state().routes.put(route);
        } else if (blePhoneReady()) {
            bleRequestRoute(req.callsign);  // the answer arrives later, from the phone
        } else {
            // Nobody to ask: forget it, the interface asks again while the flight is selected.
            std::lock_guard<std::mutex> lock(state().mutex);
            state().routes.forget(req.callsign);
        }
    }
}

// The routes for the route alerts: one at a time, one every few seconds. After a
// 429 the Wi-Fi rests as long as the service said; the phone does not. Whatever
// cannot be asked is dropped: the alerts ask again a little later.
void serveAlertRoutes() {
    const uint32_t now = nowMs();
    if (!s_alertPace.due(now)) return;
    RouteRequest req;
    if (xQueueReceive(s_alertRouteQueue, &req, 0) != pdTRUE) return;
    pr::Route route;
    bool tooMany = false;
    uint32_t waitSec = 0;
    if (wifiUsable() && s_alertPace.mayAsk(now)) {
        s_alertPace.asked(now);
        if (net::fetchAlertRoute(req.callsign, route, tooMany, waitSec)) {
            std::lock_guard<std::mutex> lock(state().mutex);
            state().routes.put(route);
            return;
        }
        if (tooMany) {
            s_alertPace.tooMany(waitSec, now);
            ESP_LOGW(TAG, "route alerts: too many requests, the Wi-Fi rests %u s", unsigned(s_alertPace.restingSec(now)));
        }
    }
    if (blePhoneReady()) {
        s_alertPace.asked(now);
        bleRequestRoute(req.callsign);  // the answer arrives later, from the phone
    }
}

void fetchOnce() {
    State& st = state();
    pr::LatLon center;
    float radiusKm;
    {
        std::lock_guard<std::mutex> lock(st.mutex);
        center = st.ui->queryCenter();
        radiusKm = st.ui->queryRadiusKm();
    }
    static std::vector<net::TrafficItem> items;
    const uint32_t t0 = nowMs();
    const bool ok = net::fetchTraffic(center, int(std::ceil(radiusKm / pr::kKmPerNm)), items);
    if (ok && items.size() > size_t(pr::Traffic::kMax)) {
        // More than the table holds: keep the nearest. (The query is a circle
        // around the screen, so the first to go are outside the picture anyway.)
        const auto nearer = [&](const net::TrafficItem& a, const net::TrafficItem& b) {
            return pr::distanceKm(center, a.aircraft.pos) < pr::distanceKm(center, b.aircraft.pos);
        };
        std::nth_element(items.begin(), items.begin() + pr::Traffic::kMax, items.end(), nearer);
        items.resize(pr::Traffic::kMax);
    }
    if (!ok) {
        if (s_wifiFailures < 100) s_wifiFailures = s_wifiFailures + 1;
        s_wifiDataOk = false;
        if (s_wifiFailures == kWifiFailuresBeforePhone) {
            ESP_LOGW(TAG, "the Wi-Fi does not deliver: %s", blePhoneReady() ? "asking the phone" : "no phone to ask");
            if (blePhoneReady()) bleSendView();
        }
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
    if (wasFailing) {
        ESP_LOGW(TAG, "the Wi-Fi delivers again");
        if (blePhoneReady()) bleSendView();  // the phone can stop sending
    }
}

void task(void*) {
    uint32_t lastFetch = 0;
    bool wasConnected = false;
    for (;;) {
        // Whoever needs this task sooner wakes it (a new view, a route to look up):
        // by itself it only has to notice the Wi-Fi coming and going, and the time.
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
        serveRoutes();
        serveAlertRoutes();

        const bool connected = net::wifiState().connected;
        if (connected != wasConnected) {
            wasConnected = connected;
            s_wifiFailures = 0;
            s_wifiDataOk = false;
            if (blePhoneReady()) bleSendView();  // the phone takes over, or hands back
            if (connected) s_kick = true;
        }
        if (!connected) continue;

        bool displayOn, alertsWatch;
        uint32_t periodMs;
        {
            std::lock_guard<std::mutex> lock(state().mutex);
            displayOn = state().ui->displayOn();
            alertsWatch = state().ui->routeAlertsWatchAsleep();
            periodMs = state().settings.refreshSec * 1000u;
        }
        if (!displayOn && !alertsWatch) continue;  // nobody is looking: save power and data
        // Asleep, only the route alerts look: rarely, and nothing comes sooner.
        if (!displayOn) periodMs = pr::RouteAlertWatch::kAsleepEverySec * 1000u;
        // While the phone is feeding us, only probe the Wi-Fi now and then.
        if (s_wifiFailures >= kWifiFailuresBeforePhone && blePhoneReady() && periodMs < 30000) periodMs = 30000;

        const uint32_t now = nowMs();
        if ((s_kick && displayOn) || lastFetch == 0 || now - lastFetch >= periodMs) {
            s_kick = false;
            lastFetch = now | 1;
            fetchOnce();
        }
    }
}

}  // namespace

void sourcesInit() {
    s_routeQueue = xQueueCreate(8, sizeof(RouteRequest));
    s_alertRouteQueue = xQueueCreate(8, sizeof(RouteRequest));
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

void sourcesRequestAlertRoute(const char* callsign) {
    RouteRequest req = {};
    snprintf(req.callsign, sizeof req.callsign, "%s", callsign);
    if (s_alertRouteQueue) xQueueSend(s_alertRouteQueue, &req, 0);  // full: dropped, asked again later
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
