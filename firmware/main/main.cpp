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
constexpr uint32_t kSaveDelayMs = 3000;

State* s_state = nullptr;
pr::MapSource* s_flashMap = nullptr;       // the map every device has; the card may hold a better one
bool s_powerOff = false;
bool s_settingsDirty = false;              // a change is waiting to be stored
uint32_t s_settingsDirtyMs = 0;            // when the latest change was made

// What the interface asks the rest of the firmware to do. Called with the
// state mutex held, so nothing here may block.
class UiHost : public pr::Host {
public:
    void viewChanged() override { sourcesViewChanged(); }
    void requestRoute(const char* callsign) override { sourcesRequestRoute(callsign); }
    void requestAlertRoute(const char* callsign) override { sourcesRequestAlertRoute(callsign); }
    void setBacklight(uint8_t percent) override { board::backlightSet(percent); }
    void powerOff() override { s_powerOff = true; }
    void settingsChanged() override { settingsTouched(); }
    void installUpdate() override { updateStart(); }
    void cardEject() override { askCard(CardRequest::Eject); }
    void cardMount() override { askCard(CardRequest::Look); }
    void cardFormat() override { askCard(CardRequest::Format); }
    void cardCheckData() override { dataCheckStart(); }
    void cardGetData() override { dataGetStart(); }
    void soundPreview() override { soundPlay(Chime::Preview); }
    void alert(pr::Alert kind) override { soundPlay(kind == pr::Alert::Emergency ? Chime::Emergency : Chime::Overhead); }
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
    s.updatePercent = int8_t(updatePercent());
    s.updateVersion = updateWaiting();
    s.mapOk = st.basemap.ok();
    s.mapOnCard = st.mapOnCard;
    const board::SdInfo sd = board::sdInfo();
    s.cardMb = sd.state == board::SdState::Mounted      ? int32_t(sd.sizeMb)
               : sd.state == board::SdState::Unreadable ? -2
               : sd.ejected                             ? -3
                                                        : -1;
    if (s.cardMb >= 0) {
        pr::proto::CardInfoMsg info;
        cardInfoGet(info);
        if (info.state == pr::proto::CardState::Ready && info.freeMb != pr::proto::kCardFreeUnknown) {
            s.cardFreeMb = int32_t(info.freeMb);
        }
    }
    // A file from the phone that stopped coming waits for the phone to return: not shown meanwhile.
    const CardTransfer incoming = cardFilesProgress();
    if (incoming.active && !incoming.quiet && incoming.size) {
        s.cardIncomingPct = int8_t(uint64_t(incoming.written) * 100 / incoming.size);
    }
    const DataDownload data = dataState();
    if (data.active) {
        s.cardIncomingPct = int8_t(data.total ? std::min<uint64_t>(uint64_t(data.done) * 100 / data.total, 100) : 0);
        s.cardIncomingFromWifi = true;
        s.dataFile = data.file;
        s.dataFileNo = data.fileNo;
        s.dataFileCount = data.fileCount;
    }
    s.dataNews = data.news;
    s.dataNewKb = (data.newBytes + 1023) / 1024;
    s.dataDownloadsEnded = data.ended;
    s.dataDownloadOk = data.ok;
    s.ssid = wifi.ssid;
    s.ip = wifi.ip;
    s.version = version();
    return s;
}

// Takes the map from the card when there is one, otherwise the one in flash.
// With the state mutex held (or before the tasks start).
void chooseMap(State& st) {
    pr::MapSource* card = cardMapOpen();
    if (card && st.basemap.open(card)) {
        st.mapOnCard = true;
        ESP_LOGI(TAG, "map from the card: %u places, %u airports", unsigned(st.basemap.placeCount()),
                 unsigned(st.basemap.airportCount()));
    } else {
        if (card) ESP_LOGW(TAG, "%s/basemap.prmap on the card is not a map this firmware reads", kCardFolder);
        st.mapOnCard = false;
        if (!s_flashMap || !st.basemap.open(s_flashMap)) {
            ESP_LOGW(TAG, "no basemap in flash: aircraft will be drawn on an empty background");
        }
    }
    cardAircraftLook(st.aircraft);  // and the tables that name the aircraft, when the card has them
    // ... and the relief, whichever map there is to shade.
    pr::MapSource* relief = cardReliefOpen();
    if (relief && st.relief.open(relief)) {
        ESP_LOGI(TAG, "relief from the card");
    } else {
        if (relief) ESP_LOGW(TAG, "%s/relief.prrel on the card is not a relief this firmware reads", kCardFolder);
        st.relief.close();
    }
    st.basemap.setRelief(&st.relief);
    if (st.ui) st.ui->invalidate();
}

void uiTask(void*) {
    State& st = state();
    pr::Canvas fb(st.frame, pr::kScreenW, pr::kScreenH);
    uint32_t lastFrame = nowMs();
    uint32_t framePeriod = 200;  // until the next frame when no key is pressed; the interface says how long
    bool panelOn = true;

    for (;;) {
        // Wait for a key, but never longer than one frame period.
        const uint32_t sinceFrame = nowMs() - lastFrame;
        board::Input in;
        bool gotKey = board::buttonsRead(in, pdMS_TO_TICKS(sinceFrame >= framePeriod ? 0 : framePeriod - sinceFrame));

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
                    case board::Input::Sides: st.ui->key(pr::Key::Sides, now); break;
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
                const int64_t before = esp_timer_get_time();
                st.ui->render(fb, status, now);
                st.drawLastUs = uint32_t(esp_timer_get_time() - before);
                if (st.drawLastUs > st.drawMaxUs) st.drawMaxUs = st.drawLastUs;
            }
            show = st.ui->displayOn() || st.testPattern;
            framePeriod = st.ui->framePeriodMs();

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
        bool cardChanged = reinit;  // the display took the bus: the card was unmounted and mounted again
        if (st.lcdPeek) {  // only this task writes the flag back, and only the console sets it
            board::displayPeek(st.frame);  // right after a frame: the panel must hold exactly this
            std::lock_guard<std::mutex> lock(st.mutex);
            st.lcdPeek = false;
            cardChanged = true;
        }
        // Asked by the console, the phone or the menu. Mounting and formatting
        // take a while: not under the mutex.
        CardRequest request;
        {
            std::lock_guard<std::mutex> lock(st.mutex);
            request = st.cardRequest;
        }
        if (request != CardRequest::None) {
            bool formatted = false;
            if (request == CardRequest::Look) {
                const uint32_t mounts = board::sdInfo().mounts;
                board::sdMount();
                // A card that came back: what was being written when it went.
                // (Not after the display's bus restarts, which mount it again
                // too: a transfer may have started since.)
                if (board::sdInfo().mounts != mounts) cardSweep();
            } else {
                cardFilesStop();  // a file arriving from the phone goes: the card is about to change
                if (request == CardRequest::Eject) board::sdUnmount();
                else formatted = board::sdFormat();  // (nothing is left on a formatted card)
            }
            std::lock_guard<std::mutex> lock(st.mutex);
            if (st.cardRequest == request) st.cardRequest = CardRequest::None;  // a newer one waits for the next round
            if (request == CardRequest::Format) st.cardFormatted = formatted;
            cardChanged = true;
        }
        if (cardChanged) {
            {
                std::lock_guard<std::mutex> lock(st.mutex);
                chooseMap(st);
            }
            updateLook();       // a new firmware may have arrived with the card
            cardInfoChanged();  // and the phone hears about it
        } else if (st.mapOnCard && cardMapFailed()) {
            // The card was pulled out, or stopped answering: do not keep asking.
            ESP_LOGW(TAG, "the map on the card cannot be read any more: back to the one in flash");
            std::lock_guard<std::mutex> lock(st.mutex);
            st.mapOnCard = false;
            if (!s_flashMap || !st.basemap.open(s_flashMap)) ESP_LOGW(TAG, "no basemap in flash either");
            st.ui->invalidate();
        }
        if (st.relief.ok() && cardReliefFailed()) {
            ESP_LOGW(TAG, "the relief on the card cannot be read any more: the land goes plain");
            std::lock_guard<std::mutex> lock(st.mutex);
            st.relief.close();
            st.ui->invalidate();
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
    bleSendConfig();
}

void settingsFlush() {
    if (!s_settingsDirty) return;
    storage::saveSettings(state().settings);
    s_settingsDirty = false;
}

void settingsApplied() {
    State& st = state();
    st.ui->invalidate();
    board::backlightSet(st.ui->backlightNow());  // off over a sleeping panel, lowered when nobody touches it
    net::clockSetTimezone(st.settings.timezone);
    settingsTouched();
    sourcesViewChanged();
}

// The rules travel in the form of their message (pr/route_alerts.h), padded to
// its largest size: one record of fixed length.
void routeAlertsSave() {
    uint8_t buf[pr::kRouteAlertsMaxBytes] = {};
    pr::encodeRouteAlerts(state().routeAlerts, buf, sizeof buf);
    storage::saveBlob("routealerts", buf, sizeof buf);
}

void wifiListChanged() {
    State& st = state();
    storage::saveWifi(st.wifi, st.wifiCount);
    net::wifiSetNetworks(st.wifi, st.wifiCount);
}

}  // namespace app

extern "C" void app_main(void) {
    using namespace app;
    board::powerStart();  // before anything else: on the battery the power stays on from here
    journalInit();
    ESP_LOGI(TAG, "Pocket Radar %s", version());

    storage::init();
    s_state = new State();
    State& st = *s_state;
    storage::loadSettings(st.settings);
    st.wifiCount = storage::loadWifi(st.wifi, storage::kMaxWifi);
    {
        uint8_t buf[pr::kRouteAlertsMaxBytes];
        st.routeAlerts.setDefaults();
        if (storage::loadBlob("routealerts", buf, sizeof buf)) pr::decodeRouteAlerts(buf, sizeof buf, st.routeAlerts);
    }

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

    cardInit();  // after the display: the card is on its bus
    s_flashMap = storage::openBasemap();
    chooseMap(st);
    updateLook();
    soundInit();
    if (!st.mapOnCard && st.basemap.ok()) {
        ESP_LOGI(TAG, "basemap: %u places, %u airports", unsigned(st.basemap.placeCount()),
                 unsigned(st.basemap.airportCount()));
    }
    st.ui.reset(new pr::Ui(st.settings, st.traffic, st.routes, &st.basemap, s_host));
    st.ui->setAircraftInfo(&st.aircraft);
    st.ui->setRouteAlerts(&st.routeAlerts);
    board::backlightSet(st.settings.brightness);

    net::wifiInit();
    net::wifiSetNetworks(st.wifi, st.wifiCount);
    net::clockInit(st.settings.timezone);
    cardFilesInit();  // before Bluetooth, which hands it what the phone sends
    bleInit();
    sourcesInit();
    consoleInit();

    xTaskCreatePinnedToCore(uiTask, "ui", 16384, nullptr, 4, nullptr, 1);
    powerInit();
    // Everything started: if this is a firmware installed a moment ago, it stays.
    soundPlay(Chime::Start);
    vTaskDelay(pdMS_TO_TICKS(3000));
    updateConfirm();
    ESP_LOGI(TAG, "ready; free heap %u internal, %u external",
             unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
}
