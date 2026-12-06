// Start-up and the interface loop.
#include <cstring>
#include <ctime>

#include "app.h"
#include "board/board.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net/net.h"
#include "pr/canvas.h"

namespace app {

namespace {

constexpr char TAG[] = "app";
constexpr uint32_t kFrameMs = 200;         // redraw period when nothing happens
constexpr uint32_t kSaveDelayMs = 3000;

State* s_state = nullptr;
bool s_powerOff = false;
bool s_settingsDirty = false;              // a change is waiting to be stored
uint32_t s_settingsDirtyMs = 0;            // when the latest change was made

// What the interface asks the rest of the firmware to do. Called with the
// state mutex held, so nothing here may block.
class UiHost : public pr::Host {
public:
    void viewChanged() override { sourcesViewChanged(); }
    void requestRoute(const char* callsign) override { sourcesRequestRoute(callsign); }
    void setBacklight(uint8_t percent) override { board::backlightSet(percent); }
    void powerOff() override { s_powerOff = true; }
    void settingsChanged() override { settingsTouched(); }
};
UiHost s_host;

pr::Status buildStatus(State& st, const net::WifiState& wifi, uint32_t now) {
    pr::Status s;
    s.link = sourcesLink();
    s.wifiConnecting = wifi.connecting;
    s.phoneConnected = blePhoneReady();
    s.batteryPct = int8_t(board::batteryPercent());
    s.timeValid = net::clockValid();
    if (s.timeValid) {
        const time_t t = time(nullptr);
        tm local;
        localtime_r(&t, &local);
        s.hour = uint8_t(local.tm_hour);
        s.minute = uint8_t(local.tm_min);
    }
    s.hasData = st.hasData;
    s.dataAgeSec = st.hasData ? (now - st.lastDataMs) / 1000 : 0;
    s.passkey = blePasskey();
    s.mapOk = st.basemap.ok();
    s.ssid = wifi.ssid;
    s.ip = wifi.ip;
    s.version = version();
    return s;
}

void uiTask(void*) {
    State& st = state();
    pr::Canvas fb(st.frame, pr::kScreenW, pr::kScreenH);
    uint32_t lastFrame = nowMs();
    bool panelOn = true;

    for (;;) {
        // Wait for a key, but never longer than one frame period.
        const uint32_t sinceFrame = nowMs() - lastFrame;
        board::Input in;
        bool gotKey = board::buttonsRead(in, pdMS_TO_TICKS(sinceFrame >= kFrameMs ? 0 : kFrameMs - sinceFrame));

        const net::WifiState wifi = net::wifiState();
        bool show;
        bool reinit;
        {
            std::lock_guard<std::mutex> lock(st.mutex);
            const uint32_t now = nowMs();
            reinit = st.lcdReinit;
            while (gotKey) {
                switch (in) {
                    case board::Input::Left: st.ui->key(pr::Key::Left, now); break;
                    case board::Input::Right: st.ui->key(pr::Key::Right, now); break;
                    case board::Input::Ok: st.ui->key(pr::Key::Ok, now); break;
                    case board::Input::OkLong: st.ui->key(pr::Key::OkLong, now); break;
                    case board::Input::PowerHold: s_powerOff = true; break;
                }
                gotKey = board::buttonsRead(in, 0);
            }
            st.traffic.advance((now - lastFrame) / 1000.0f);
            lastFrame = now;

            if (st.testPattern) {
                board::displayTestPattern(st.frame);
            } else {
                const pr::Status status = buildStatus(st, wifi, now);
                st.ui->render(fb, status, now);
            }
            show = st.ui->displayOn() || st.testPattern;

            // `now` was read before the keys were handled, so the change can be
            // newer than it: compare as signed, or the wait would be skipped.
            if (s_settingsDirty && (int32_t(now - s_settingsDirtyMs) > int32_t(kSaveDelayMs) || s_powerOff)) {
                settingsFlush();
            }
            if (st.lcdChanged) {  // from the console: applied here, between two frames
                st.lcdChanged = false;
                board::displayApply(st.lcd);
            }
        }

        if (s_powerOff) board::powerOff();

        if (reinit) {  // asked from the console after a wire was fixed
            board::displayReinit();  // takes half a second: not under the mutex
            panelOn = true;
            std::lock_guard<std::mutex> lock(st.mutex);
            board::displayApply(st.lcd);
            st.lcdReinit = false;
        }
        if (show != panelOn) {
            panelOn = show;
            if (show) board::displayWake();
            else board::displaySleep();
        }
        if (show) board::displayPush(st.frame);
        if (st.lcdPeek) {  // only this task writes the flag back, and only the console sets it
            board::displayPeek(st.frame);  // right after a frame: the panel must hold exactly this
            std::lock_guard<std::mutex> lock(st.mutex);
            st.lcdPeek = false;
        }
    }
}

}  // namespace

State& state() {
    return *s_state;
}

uint32_t nowMs() {
    return uint32_t(esp_timer_get_time() / 1000);
}

const char* version() {
    return esp_app_get_description()->version;
}

void settingsTouched() {
    s_settingsDirtyMs = nowMs();
    s_settingsDirty = true;
}

void settingsFlush() {
    if (!s_settingsDirty) return;
    storage::saveSettings(state().settings);
    s_settingsDirty = false;
}

void settingsApplied() {
    State& st = state();
    st.ui->invalidate();
    if (st.ui->displayOn()) board::backlightSet(st.settings.brightness);  // not over a sleeping panel
    net::clockSetTimezone(st.settings.timezone);
    settingsTouched();
    sourcesViewChanged();
}

void wifiListChanged() {
    State& st = state();
    storage::saveWifi(st.wifi, st.wifiCount);
    net::wifiSetNetworks(st.wifi, st.wifiCount);
}

}  // namespace app

extern "C" void app_main(void) {
    using namespace app;
    journalInit();
    ESP_LOGI(TAG, "Pocket Radar %s", version());

    storage::init();
    s_state = new State();
    State& st = *s_state;
    storage::loadSettings(st.settings);
    st.wifiCount = storage::loadWifi(st.wifi, storage::kMaxWifi);

    // Display first, so that something is visible while the rest starts.
    st.lcd = board::lcdDefaults();
    storage::loadBlob("lcd", &st.lcd, sizeof st.lcd);
    board::backlightInit();
    board::displayInit(st.lcd);
    board::buttonsInit();
    board::batteryInit();

    st.frame = static_cast<uint16_t*>(heap_caps_malloc(pr::kScreenW * pr::kScreenH * 2, MALLOC_CAP_DEFAULT));
    assert(st.frame);
    memset(st.frame, 0, pr::kScreenW * pr::kScreenH * 2);

    pr::MapSource* map = storage::openBasemap();
    if (!map || !st.basemap.open(map)) {
        ESP_LOGW(TAG, "no basemap in flash: aircraft will be drawn on an empty background");
    } else {
        ESP_LOGI(TAG, "basemap: %u places, %u airports", unsigned(st.basemap.placeCount()),
                 unsigned(st.basemap.airportCount()));
    }
    st.ui.reset(new pr::Ui(st.settings, st.traffic, st.routes, &st.basemap, s_host));
    board::backlightSet(st.settings.brightness);

    net::wifiInit();
    net::wifiSetNetworks(st.wifi, st.wifiCount);
    net::clockInit(st.settings.timezone);
    bleInit();
    sourcesInit();
    consoleInit();

    xTaskCreatePinnedToCore(uiTask, "ui", 16384, nullptr, 4, nullptr, 1);
    ESP_LOGI(TAG, "ready; free heap %u internal, %u external",
             unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
}
