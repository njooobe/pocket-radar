// Bluetooth LE link to the phone app. The protocol is in protocol/ble-protocol.md
// and its encoding in the core (pr/protocol.h): this file is only the transport.
#include <cmath>
#include <cstring>

#include "app.h"
#include "board/board.h"
#include "esp_log.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "net/net.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "pr/phone_link.h"
#include "pr/protocol.h"
#include "sdkconfig.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

extern "C" void ble_store_config_init(void);

namespace app {

namespace {

constexpr char TAG[] = "ble";
namespace proto = pr::proto;

#ifdef CONFIG_PR_BLE_PAIRING
constexpr bool kPairing = true;
#else
constexpr bool kPairing = false;
#endif

// 7a1e000x-5c1d-4e8a-9b6f-2d3c4b5a6978, least significant byte first.
#define PR_UUID(n) BLE_UUID128_INIT(0x78, 0x69, 0x5a, 0x4b, 0x3c, 0x2d, 0x6f, 0x9b, 0x8a, 0x4e, 0x1d, 0x5c, n, 0x00, 0x1e, 0x7a)
const ble_uuid128_t kServiceUuid = PR_UUID(0x01);
const ble_uuid128_t kRxUuid = PR_UUID(0x02);
const ble_uuid128_t kTxUuid = PR_UUID(0x03);

constexpr uint16_t kNoConn = BLE_HS_CONN_HANDLE_NONE;
// Work for the sender task.
constexpr uint32_t kSendStatus = 1, kSendView = 2, kSendConfig = 4, kSendRoutes = 8, kSendFileState = 16,
                   kSendCardInfo = 32, kSendDataState = 64, kSendRouteAlerts = 128;
// How quick the link should be (see setLinkPace).
enum class Pace : uint8_t { Idle, Traffic, Files };
void setLinkPace(uint16_t conn, Pace pace);
Pace wantedPace();
volatile uint16_t s_idlePaceMs = CONFIG_PR_BLE_IDLE_PACE_MS;  // how often the phone is heard when it only stands by

uint8_t s_ownAddrType;
uint16_t s_conn = kNoConn;
uint16_t s_txHandle = 0;
volatile bool s_subscribed = false;
volatile bool s_secure = false;     // encrypted and authenticated, or pairing not required
volatile bool s_hello = false;      // the app introduced itself
volatile bool s_synced = false;     // the Bluetooth stack is up
volatile bool s_paused = false;     // switched off from the console, for tests
volatile bool s_resting = false;    // nobody needs the phone: no calling out, no link (see phoneNeeded)
// Following the phone: its position is good for as long as we stay on the Wi-Fi
// network we were on when it told us (an access point does not travel).
constexpr uint32_t kNoJoin = UINT32_MAX;
volatile uint32_t s_posJoin = kNoJoin;      // the Wi-Fi join during which the phone last told where it is
volatile bool s_posThisLink = false;        // it told us on the connection in use
volatile uint32_t s_rxPackets = 0;  // received from the phone since the start, for the status
volatile uint32_t s_rxBytes = 0;
volatile uint32_t s_passkey = 0;
volatile int8_t s_lastRssi = 0;     // how strongly the phone was last heard
volatile uint16_t s_radioBytes = 27;  // longest radio packet the phone sends us (27 until both agree on more)
volatile uint32_t s_lastTrafficMs = 0;
proto::Reassembler s_rx;
TaskHandle_t s_sender = nullptr;
QueueHandle_t s_routeQueue = nullptr;

ble_gatt_chr_def s_chars[3];
ble_gatt_svc_def s_services[2];

void startAdvertising();
constexpr uint32_t kEagerAdvMs = 60000;
uint32_t s_advSinceMs = 0;    // when we started calling out for a phone (0: not calling)
bool s_advEager = false;      // calling often

bool ready() {
    return s_conn != kNoConn && s_secure && s_hello;
}

void wake(uint32_t what) {
    if (s_sender) xTaskNotify(s_sender, what, eSetBits);
}

// ---- outgoing ---------------------------------------------------------------

bool sendMessage(const uint8_t* msg, size_t len) {
    const uint16_t conn = s_conn;
    if (conn == kNoConn || !s_subscribed || !s_secure) return false;
    const uint16_t mtu = ble_att_mtu(conn);
    const size_t maxPacket = mtu > 23 ? mtu - 3 : 20;
    proto::Fragmenter frag(msg, len, maxPacket);
    uint8_t packet[517];
    size_t n;
    while ((n = frag.next(packet)) > 0) {
        for (int attempt = 0;; ++attempt) {
            os_mbuf* om = ble_hs_mbuf_from_flat(packet, uint16_t(n));
            const int rc = om ? ble_gatts_notify_custom(conn, s_txHandle, om) : BLE_HS_ENOMEM;
            if (rc == 0) break;
            // Out of buffers: the radio is still sending the previous packets.
            if ((rc != BLE_HS_ENOMEM && rc != BLE_HS_EBUSY) || attempt > 100) return false;
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
    return true;
}

void sendStatus(bool resting = false) {
    proto::StatusMsg s;
    if (resting) s.flags |= proto::kStatusResting;
    unsigned a = 0, b = 0, c = 0;
    sscanf(version(), "%u.%u.%u", &a, &b, &c);
    s.fw[0] = uint8_t(a);
    s.fw[1] = uint8_t(b);
    s.fw[2] = uint8_t(c);
    const int pct = board::batteryPercent();
    s.battery = pct < 0 ? 255 : uint8_t(pct);
    if (net::wifiState().connected) s.flags |= proto::kStatusWifiUp;
    {
        std::lock_guard<std::mutex> lock(state().mutex);
        if (state().basemap.ok()) s.flags |= proto::kStatusMapOk;
        if (state().mapOnCard) s.flags |= proto::kStatusMapOnCard;
    }
    if (board::sdInfo().state == board::SdState::Mounted) s.flags |= proto::kStatusCard;
    if (updateWaiting()[0]) s.flags |= proto::kStatusUpdateWaiting;
    if (soundFitted()) s.flags |= proto::kStatusSpeaker;
    uint8_t buf[16];
    sendMessage(buf, proto::encodeStatus(s, buf));
}

void sendView() {
    proto::ViewMsg v;
    {
        State& st = state();
        std::lock_guard<std::mutex> lock(st.mutex);
        v.center = st.ui->queryCenter();
        v.radiusNm = uint16_t(std::ceil(st.ui->queryRadiusKm() / pr::kKmPerNm));
        v.refreshSec = st.settings.refreshSec;
        if (st.ui->followingPhone()) v.flags |= proto::kViewFollowPhone;
        if (st.ui->routeAlertsWatchAsleep()) v.refreshSec = pr::RouteAlertWatch::kAsleepEverySec;  // only the route alerts look
        else if (!st.ui->displayOn()) v.refreshSec = 0;  // screen off: nothing to send
    }
    if (sourcesWantPhoneTraffic() && v.refreshSec) v.flags |= proto::kViewWantTraffic;
    uint8_t buf[24];
    sendMessage(buf, proto::encodeView(v, buf));
}

void sendConfig() {
    uint8_t buf[512];
    static_assert(sizeof buf >= 1 + pr::kSettingsMaxBytes + storage::kMaxWifi * (2 + 32), "every setting and network name fits");
    size_t n = 0;
    buf[n++] = uint8_t(proto::Msg::Config);
    {
        State& st = state();
        std::lock_guard<std::mutex> lock(st.mutex);
        n += pr::encodeSettings(st.settings, buf + n, sizeof buf - n);
        // The names of the saved networks, never their passwords.
        for (int i = 0; i < st.wifiCount; ++i) {
            const size_t len = strlen(st.wifi[i].ssid);
            if (n + 2 + len > sizeof buf) break;
            buf[n++] = pr::tlv::kWifiSsid;
            buf[n++] = uint8_t(len);
            memcpy(buf + n, st.wifi[i].ssid, len);
            n += len;
        }
    }
    sendMessage(buf, n);
}

// When Bluetooth rests and when it comes back: see pr/phone_link.h.
pr::PhoneLink s_phoneLink;

// True while the position the phone gave still describes where we are.
bool positionHolds() {
    const net::WifiState wifi = net::wifiState();
    return wifi.connected && s_posJoin == wifi.joins;
}

bool phoneNeeded() {
    if (ready() && s_posThisLink) {
        const net::WifiState wifi = net::wifiState();
        if (wifi.connected) s_posJoin = wifi.joins;  // the phone is here: what it said holds for this network
    }
    pr::PhoneNeeds needs;
    {
        std::lock_guard<std::mutex> lock(state().mutex);
        const State& st = state();
        needs.always = st.settings.phoneAlways;
        needs.followPhone = st.settings.activePlace == pr::Settings::kFollowPhone;
        needs.doorOpen = st.ui->doorOpen();
    }
    needs.positionHolds = positionHolds();
    needs.wifiDelivers = !sourcesWantPhoneTraffic();
    needs.pairing = s_passkey != 0;
    return s_phoneLink.needed(needs, nowMs());
}

void applyRest() {
    if (!s_synced || s_paused) return;
    const bool rest = !phoneNeeded();
    if (rest == s_resting) return;
    s_resting = rest;
    if (rest) {
        ESP_LOGI(TAG, "nobody needs the phone: Bluetooth rests");
        ble_gap_adv_stop();
        if (s_conn != kNoConn) {
            if (ready()) {
                // Tell the app why, and give the notice two turns of the link to leave.
                sendStatus(true);
                vTaskDelay(pdMS_TO_TICKS(2 * s_idlePaceMs + 200));
            }
            if (s_conn != kNoConn) ble_gap_terminate(s_conn, BLE_ERR_REM_USER_CONN_TERM);
        }
    } else {
        ESP_LOGI(TAG, "the phone is needed or let in: calling out");
        s_advSinceMs = 0;  // often, for the first minute
        if (s_conn == kNoConn) startAdvertising();
    }
}

void sendFileState() {
    proto::FileStateMsg s;
    if (!cardFileReport(s)) return;  // a file is being prepared: the phone waits for this answer
    uint8_t buf[proto::kFileStateSize];
    sendMessage(buf, proto::encodeFileState(s, buf));
}

// The file the device is downloading by itself, or how the last one ended.
void sendDataState() {
    proto::FileStateMsg s;
    if (!dataFileReport(s)) return;
    uint8_t buf[proto::kFileStateSize];
    sendMessage(buf, proto::encodeFileState(s, buf));
}

void sendCardInfo() {
    proto::CardInfoMsg c;
    cardInfoGet(c);
    uint8_t buf[proto::kCardInfoMax];
    sendMessage(buf, proto::encodeCardInfo(c, buf));
}

void sendRouteAlerts() {
    uint8_t buf[proto::kRouteAlertsMsgMax];
    size_t n;
    {
        State& st = state();
        std::lock_guard<std::mutex> lock(st.mutex);
        n = proto::encodeRouteAlertsMsg(proto::Msg::RouteAlerts, st.routeAlerts, buf);
    }
    sendMessage(buf, n);
}

void senderTask(void*) {
    uint32_t lastStatusMs = 0;
    bool lastDisplayOn = true;
    Pace pace = Pace::Idle;
    for (;;) {
        uint32_t what = 0;
        xTaskNotifyWait(0, UINT32_MAX, &what, pdMS_TO_TICKS(1000));
        applyRest();
        if (!ready()) {
            xQueueReset(s_routeQueue);  // the interface asks again by itself (see Ui::render)
            // If advertising could not be restarted when the phone left, try again.
            // Not at the first look: advertising also stops the instant a phone
            // connects, a moment before we are told, and calling out then is an
            // error in the log at every connection.
            static int silentTicks = 0;
            silentTicks = (s_synced && s_conn == kNoConn && !ble_gap_adv_active()) ? silentTicks + 1 : 0;
            if (silentTicks >= 2) {
                silentTicks = 0;
                startAdvertising();
            }
            // After a minute of calling often, call rarely.
            if (s_synced && s_conn == kNoConn && s_advEager && nowMs() - s_advSinceMs >= kEagerAdvMs &&
                ble_gap_adv_active()) {
                ble_gap_adv_stop();
                startAdvertising();
            }
            continue;
        }
        // Note now and then how strongly the phone is heard: when the link drops,
        // it tells a phone that walked away from one that was simply not heard.
        static uint8_t rssiTick = 0;
        if (++rssiTick >= 5) {
            rssiTick = 0;
            blePhoneRssi();
        }
        // The phone must stop sending while the screen is off, and resume after.
        bool displayOn;
        {
            std::lock_guard<std::mutex> lock(state().mutex);
            displayOn = state().ui->displayOn();
        }
        if (displayOn != lastDisplayOn) {
            lastDisplayOn = displayOn;
            what |= kSendView;
        }
        // Once a minute both are repeated: a notification that could not be sent
        // (the phone was busy) must not leave the phone downloading, or idle, forever.
        if (nowMs() - lastStatusMs > 60000) what |= kSendStatus | kSendView;

        if (what & kSendStatus) {
            sendStatus();
            lastStatusMs = nowMs();
        }
        if (what & kSendConfig) sendConfig();
        if (what & kSendView) sendView();
        if (what & kSendFileState) sendFileState();
        // A file of the list on its way over Wi-Fi: how far it is, every second.
        if (dataState().fileNo) what |= kSendDataState;
        if (what & kSendDataState) sendDataState();
        if (what & kSendCardInfo) sendCardInfo();
        if (what & kSendRouteAlerts) sendRouteAlerts();
        // The view says whether the phone has to deliver the aircraft, and a file
        // on its way wants the link as quick as it gets: pace it to match. Asked
        // again with every view, in case the phone did not agree the first time.
        const Pace wanted = wantedPace();
        if (wanted != pace || (what & kSendView)) {
            pace = wanted;
            setLinkPace(s_conn, pace);
        }
        char callsign[9];
        while (xQueueReceive(s_routeQueue, callsign, 0) == pdTRUE) {
            uint8_t buf[16];
            sendMessage(buf, proto::encodeRouteReq(callsign, buf));
        }
    }
}

// ---- incoming ---------------------------------------------------------------

// Collects the Wi-Fi networks found in a configuration message.
struct WifiCollector : pr::WifiSink {
    bool touched = false;
    void wifiClear() override {
        state().wifiCount = 0;
        touched = true;
    }
    void wifiAdd(const char* ssid, const char* password) override {
        State& st = state();
        int slot = -1;
        for (int i = 0; i < st.wifiCount; ++i) {
            if (!strcmp(st.wifi[i].ssid, ssid)) slot = i;
        }
        if (slot < 0) {
            if (st.wifiCount == storage::kMaxWifi) return;
            slot = st.wifiCount++;
        }
        snprintf(st.wifi[slot].ssid, sizeof st.wifi[slot].ssid, "%s", ssid);
        snprintf(st.wifi[slot].password, sizeof st.wifi[slot].password, "%s", password);
        touched = true;
    }
    void wifiRemove(const char* ssid) override {
        State& st = state();
        for (int i = 0; i < st.wifiCount; ++i) {
            if (strcmp(st.wifi[i].ssid, ssid) != 0) continue;
            for (int k = i; k + 1 < st.wifiCount; ++k) st.wifi[k] = st.wifi[k + 1];
            --st.wifiCount;
            touched = true;
            return;
        }
    }
};

// How often the two radios meet. The phone chooses it, and it matters: the chip
// has one radio for Bluetooth and Wi-Fi, and a phone that calls every few
// milliseconds leaves the Wi-Fi no room to join its network.
void logLinkTiming(uint16_t conn) {
    ble_gap_conn_desc desc;
    if (ble_gap_conn_find(conn, &desc) != 0) return;
    ESP_LOGI(TAG, "link timing: every %u.%02u ms, latency %u, timeout %u ms", unsigned(desc.conn_itvl * 5 / 4),
             unsigned(desc.conn_itvl * 125 % 100), unsigned(desc.conn_latency),
             unsigned(desc.supervision_timeout * 10));
}

// The pace of the link is the peripheral's biggest say in its own consumption:
// at every connection event the radio wakes up, 33 times a second at the
// 30 ms Android picks by itself. While the phone delivers the aircraft the
// link stays fairly quick (75-100 ms). While it has nothing to deliver we ask for a
// quarter of a second: the radio wakes four times a second, and whatever the
// phone sends waits a quarter of a second at most. While it sends a file for
// the card, for a few minutes, as quick as the phone allows (7.5-15 ms).
//
//
// A slow link has fewer chances of being heard before it is given up for lost:
// with a phone at the edge of its range, 22 chances in 6 seconds were not
// enough and the link dropped every minute or so. While the phone only stands
// by, nobody minds learning late that it has gone, so the slow pace comes with
// a patience of 20 seconds.
//
// (Asking for the right to skip events instead - "peripheral latency" - looked
// better on paper and lost the link five seconds after every request, with
// this controller and an Android 17 phone. Do not bring it back untested.)
void setLinkPace(uint16_t conn, Pace pace) {
    ble_gap_conn_desc desc;
    if (ble_gap_conn_find(conn, &desc) != 0) return;
    ble_gap_upd_params params = {};
    const uint16_t idle = s_idlePaceMs * 4 / 5;  // in units of 1.25 ms
    // Traffic: 75-100 ms. A snapshot of thirty aircraft is six packets, which
    // fit in one or two turns; at 30-50 ms the radio woke twice as often for
    // nothing (measured: 20 wake-ups a second, 16% of the time awake).
    switch (pace) {
        case Pace::Files:
            params.itvl_min = 6;
            params.itvl_max = 12;
            params.supervision_timeout = 400;  // 4 s, in units of 10 ms
            break;
        case Pace::Traffic:
            params.itvl_min = 60;
            params.itvl_max = 80;
            params.supervision_timeout = 600;
            break;
        case Pace::Idle:
            params.itvl_min = idle;
            params.itvl_max = uint16_t(idle + idle / 6);
            params.supervision_timeout = 2000;
            break;
    }
    params.latency = 0;
    if (desc.conn_itvl >= params.itvl_min && desc.conn_itvl <= params.itvl_max && desc.conn_latency == params.latency &&
        desc.supervision_timeout == params.supervision_timeout) {
        return;
    }
    const int rc = ble_gap_update_params(conn, &params);
    if (rc != 0 && rc != BLE_HS_EALREADY) ESP_LOGW(TAG, "could not ask for another pace of the link (%d)", rc);
}

Pace wantedPace() {
    if (cardFilesReceiving()) return Pace::Files;
    return sourcesWantPhoneTraffic() ? Pace::Traffic : Pace::Idle;
}

void handleTraffic(const uint8_t* msg, size_t len) {
    if (len < proto::kTrafficHeaderSize) return;
    const uint8_t flags = msg[1], count = msg[2];
    if (len < proto::kTrafficHeaderSize + size_t(count) * proto::kTrafficRecordSize) return;
    if (!sourcesWantPhoneTraffic()) return;  // the Wi-Fi is doing the job
    State& st = state();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (flags & proto::kTrafficFirst) st.traffic.beginSnapshot();
    const uint8_t* p = msg + proto::kTrafficHeaderSize;
    for (int i = 0; i < count; ++i, p += proto::kTrafficRecordSize) {
        pr::Aircraft a;
        float age;
        proto::decodeTrafficRecord(p, a, age);
        st.traffic.add(a, age);
    }
    if (flags & proto::kTrafficLast) {
        st.traffic.endSnapshot();
        st.hasData = true;
        st.lastDataMs = nowMs();
        st.dataLink = pr::LinkKind::Phone;
        s_lastTrafficMs = st.lastDataMs;
    }
}

void handleMessage(const uint8_t* msg, size_t len) {
    if (len == 0) return;
    State& st = state();
    switch (proto::Msg(msg[0])) {
        case proto::Msg::Hello: {
            proto::Hello h;
            if (!proto::decodeHello(msg, len, h)) break;
            ESP_LOGI(TAG, "app connected, protocol %u", h.version);
            if (h.unixTime) net::clockSetUnix(h.unixTime);
            s_hello = true;
            wake(kSendStatus | kSendConfig | kSendView | kSendRouteAlerts);
            break;
        }
        case proto::Msg::Traffic:
            handleTraffic(msg, len);
            break;
        case proto::Msg::Route: {
            pr::Route r;
            if (!proto::decodeRoute(msg, len, r)) break;
            std::lock_guard<std::mutex> lock(st.mutex);
            st.routes.put(r);
            break;
        }
        case proto::Msg::Location: {
            pr::LatLon p;
            if (!proto::decodeLocation(msg, len, p)) break;
            std::lock_guard<std::mutex> lock(st.mutex);
            st.ui->setPhoneLocation(p);  // which asks for the aircraft again when the view follows it
            s_posThisLink = true;
            break;
        }
        case proto::Msg::ConfigSet: {
            WifiCollector wifi;
            {
                std::lock_guard<std::mutex> lock(st.mutex);
                if (!pr::applySettings(st.settings, msg + 1, len - 1, &wifi)) {
                    ESP_LOGW(TAG, "configuration message damaged: applied what was readable");
                }
                if (wifi.touched) wifiListChanged();
                settingsApplied();
            }
            wake(kSendConfig | kSendView);
            break;
        }
        case proto::Msg::ConfigGet:
            wake(kSendConfig);
            break;
        case proto::Msg::RouteAlertsSet: {
            pr::RouteAlerts a;
            if (!proto::decodeRouteAlertsMsg(msg, len, proto::Msg::RouteAlertsSet, a)) break;
            {
                std::lock_guard<std::mutex> lock(st.mutex);
                st.routeAlerts = a;
                routeAlertsSave();
            }
            sourcesViewChanged();  // the area to download follows whether the alerts are on
            wake(kSendRouteAlerts);
            break;
        }
        case proto::Msg::FileBegin: {
            proto::FileBeginMsg f;
            if (proto::decodeFileBegin(msg, len, f)) cardFileBegin(f);
            break;
        }
        case proto::Msg::FileData: {
            uint32_t offset;
            const uint8_t* data;
            size_t n;
            if (proto::decodeFileData(msg, len, offset, data, n)) cardFileData(offset, data, n);
            break;
        }
        case proto::Msg::CardAsk: {
            proto::CardAskMsg a;
            if (proto::decodeCardAsk(msg, len, a)) cardAsk(a);
            break;
        }
        default:
            break;  // unknown: a newer app talking to an older device
    }
}

int onAccess(uint16_t conn, uint16_t, ble_gatt_access_ctxt* ctxt, void*) {
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_READ_NOT_PERMITTED;
    if (!s_secure) return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
    static uint8_t packet[520];
    uint16_t len = 0;
    if (ble_hs_mbuf_to_flat(ctxt->om, packet, sizeof packet, &len) != 0) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    s_rxPackets = s_rxPackets + 1;
    s_phoneLink.spoke(nowMs());  // the phone is talking: stay
    s_rxBytes = s_rxBytes + len;
    if (s_rx.push(packet, len)) handleMessage(s_rx.message().data(), s_rx.message().size());
    return 0;
}

// ---- connection -------------------------------------------------------------

void refreshSecurity(uint16_t conn) {
    ble_gap_conn_desc desc;
    if (ble_gap_conn_find(conn, &desc) != 0) return;
    // Only a link paired with the code on the display, with a full-size key, may
    // talk to us: Wi-Fi passwords travel over it.
    s_secure = !kPairing ||
               (desc.sec_state.encrypted && desc.sec_state.authenticated && desc.sec_state.key_size == 16);
}

int onGapEvent(ble_gap_event* event, void*) {
    switch (event->type) {
        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status != 0) {
                startAdvertising();
                break;
            }
            s_conn = event->connect.conn_handle;
            s_radioBytes = 27;  // what every link starts with
            s_posThisLink = false;
            s_hello = false;
            s_subscribed = false;
            s_rx.reset();
            refreshSecurity(s_conn);
            ESP_LOGI(TAG, "phone connected");
            logLinkTiming(s_conn);
            if (kPairing) ble_gap_security_initiate(s_conn);
            break;

        case BLE_GAP_EVENT_CONN_UPDATE:
            if (event->conn_update.status != 0) {
                ESP_LOGW(TAG, "link timing not changed (status %d)", event->conn_update.status);
            }
            logLinkTiming(event->conn_update.conn_handle);
            break;

        case BLE_GAP_EVENT_DISCONNECT:
            // 520: the phone was not heard any more (out of range, or switched off);
            // 531: the phone closed the link. The strength says which kind of 520 it was.
            ESP_LOGI(TAG, "phone disconnected (reason %d, last heard at %d dBm)", event->disconnect.reason, int(s_lastRssi));
            s_conn = kNoConn;
            s_hello = false;
            s_subscribed = false;
            s_secure = false;
            s_passkey = 0;
            s_posThisLink = false;
            // Where the phone said we are stays true while we are on the same
            // Wi-Fi network; otherwise the map goes back to the saved place.
            if (!positionHolds()) {
                s_posJoin = kNoJoin;
                std::lock_guard<std::mutex> lock(state().mutex);
                state().ui->clearPhoneLocation();
            }
            s_advSinceMs = 0;  // the phone was here a moment ago: call often again
            startAdvertising();
            break;

        case BLE_GAP_EVENT_ADV_COMPLETE:
            startAdvertising();
            break;

        // How the radio carries the data: packet length and rate. Long
        // packets and the 2 Mbit/s rate are what make a file travel quickly.
        case BLE_GAP_EVENT_DATA_LEN_CHG:
            s_radioBytes = event->data_len_chg.max_rx_octets;
            ESP_LOGI(TAG, "radio packets: up to %u bytes in, %u out", unsigned(event->data_len_chg.max_rx_octets),
                     unsigned(event->data_len_chg.max_tx_octets));
            break;

        case BLE_GAP_EVENT_PHY_UPDATE_COMPLETE:
            ESP_LOGI(TAG, "radio rate: %s in, %s out (status %d)", event->phy_updated.rx_phy == BLE_GAP_LE_PHY_2M ? "2M" : "1M",
                     event->phy_updated.tx_phy == BLE_GAP_LE_PHY_2M ? "2M" : "1M", event->phy_updated.status);
            break;

        case BLE_GAP_EVENT_SUBSCRIBE:
            if (event->subscribe.attr_handle == s_txHandle) s_subscribed = event->subscribe.cur_notify;
            break;

        case BLE_GAP_EVENT_ENC_CHANGE:
            s_passkey = 0;
            refreshSecurity(event->enc_change.conn_handle);
            if (event->enc_change.status != 0) {
                ESP_LOGW(TAG, "pairing failed (%d)", event->enc_change.status);
                ble_gap_terminate(event->enc_change.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
            } else if (s_secure) {
                ESP_LOGI(TAG, "link encrypted");
            } else {
                // Paired without the code (or with a weak key): not a phone we
                // accept. Its bond must not take a place among the real ones.
                ESP_LOGW(TAG, "link encrypted but not authenticated: refused");
                ble_gap_conn_desc desc;
                if (ble_gap_conn_find(event->enc_change.conn_handle, &desc) == 0) {
                    ble_store_util_delete_peer(&desc.peer_id_addr);
                }
                ble_gap_terminate(event->enc_change.conn_handle, BLE_ERR_AUTH_FAIL);
            }
            break;

        case BLE_GAP_EVENT_PASSKEY_ACTION:
            if (event->passkey.params.action == BLE_SM_IOACT_DISP) {
                ble_sm_io io = {};
                io.action = BLE_SM_IOACT_DISP;
                io.passkey = esp_random() % 1000000;
                if (io.passkey == 0) io.passkey = 1;  // zero means "nothing to show"
                s_passkey = io.passkey;
                ESP_LOGI(TAG, "pairing code %06u", unsigned(io.passkey));
                ble_sm_inject_io(event->passkey.conn_handle, &io);
            }
            break;

        case BLE_GAP_EVENT_REPEAT_PAIRING: {
            // The phone forgot us: drop the old bond and pair again.
            ble_gap_conn_desc desc;
            if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) {
                ble_store_util_delete_peer(&desc.peer_id_addr);
            }
            return BLE_GAP_REPEAT_PAIRING_RETRY;
        }

        case BLE_GAP_EVENT_MTU:
            ESP_LOGI(TAG, "packet size %u", event->mtu.value);
            break;

        default:
            break;
    }
    return 0;
}

void startAdvertising() {
    if (s_paused || s_resting || s_conn != kNoConn) return;  // one phone at a time
    ble_hs_adv_fields fields = {};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.uuids128 = &kServiceUuid;
    fields.num_uuids128 = 1;
    fields.uuids128_is_complete = 1;
    ble_gap_adv_set_fields(&fields);

    ble_hs_adv_fields rsp = {};
    const char* name = ble_svc_gap_device_name();
    rsp.name = reinterpret_cast<const uint8_t*>(name);
    rsp.name_len = uint8_t(strlen(name));
    rsp.name_is_complete = 1;
    ble_gap_adv_rsp_set_fields(&rsp);

    ble_gap_adv_params params = {};
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    // Calling out costs the radio a wake-up each time. For the first minute
    // (the phone is probably near: it has just left, or we have just started)
    // three times a second, so that it finds us at once; after that once a
    // second, which a phone that comes back still hears within a few of its
    // listening turns.
    const bool eager = s_advSinceMs == 0 || nowMs() - s_advSinceMs < kEagerAdvMs;
    if (s_advSinceMs == 0) s_advSinceMs = nowMs() | 1;
    s_advEager = eager;
    params.itvl_min = BLE_GAP_ADV_ITVL_MS(eager ? 300 : 1000);
    params.itvl_max = BLE_GAP_ADV_ITVL_MS(eager ? 400 : 1200);
    const int rc = ble_gap_adv_start(s_ownAddrType, nullptr, BLE_HS_FOREVER, &params, onGapEvent, nullptr);
    // ENOMEM: the one connection we allow is being set up right now.
    if (rc != 0 && rc != BLE_HS_EALREADY && rc != BLE_HS_ENOMEM) ESP_LOGW(TAG, "cannot advertise (%d)", rc);
}

void onSync() {
    ble_hs_util_ensure_addr(0);
    ble_hs_id_infer_auto(0, &s_ownAddrType);
    s_synced = true;
    startAdvertising();
}

void hostTask(void*) {
    nimble_port_run();
    nimble_port_freertos_deinit();
}

}  // namespace

void bleInit() {
    s_routeQueue = xQueueCreate(8, 9);
    if (nimble_port_init() != ESP_OK) {
        ESP_LOGE(TAG, "Bluetooth did not start: the device works over Wi-Fi only");
        return;
    }
    ble_hs_cfg.sync_cb = onSync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = kPairing ? BLE_SM_IO_CAP_DISP_ONLY : BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_bonding = kPairing ? 1 : 0;
    ble_hs_cfg.sm_mitm = kPairing ? 1 : 0;
    ble_hs_cfg.sm_sc = 1;
    // No legacy pairing: its six-digit code can be recovered from a recording
    // of the exchange. Every phone since Android 5 supports the newer method.
    ble_hs_cfg.sm_sc_only = kPairing ? 1 : 0;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    ble_svc_gap_init();
    ble_svc_gatt_init();

    s_chars[0].uuid = &kRxUuid.u;
    s_chars[0].access_cb = onAccess;
    s_chars[0].flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP;
    s_chars[1].uuid = &kTxUuid.u;
    s_chars[1].access_cb = onAccess;
    s_chars[1].val_handle = &s_txHandle;
    s_chars[1].flags = BLE_GATT_CHR_F_NOTIFY;
    if (kPairing) {
        s_chars[0].flags |= BLE_GATT_CHR_F_WRITE_ENC | BLE_GATT_CHR_F_WRITE_AUTHEN;
    }
    s_services[0].type = BLE_GATT_SVC_TYPE_PRIMARY;
    s_services[0].uuid = &kServiceUuid.u;
    s_services[0].characteristics = s_chars;
    if (ble_gatts_count_cfg(s_services) != 0 || ble_gatts_add_svcs(s_services) != 0) {
        ESP_LOGE(TAG, "cannot register the service");
        return;
    }
    ble_svc_gap_device_name_set(CONFIG_PR_BLE_NAME);
    ble_store_config_init();

    xTaskCreate(senderTask, "ble_tx", 6144, nullptr, 3, &s_sender);
    nimble_port_freertos_init(hostTask);
}

bool blePhoneReady() {
    return ready();
}

uint32_t blePasskey() {
    return s_passkey;
}

void bleSendView() {
    wake(kSendView);
}

void bleSendConfig() {
    wake(kSendConfig);
}

void bleFileState() {
    wake(kSendFileState);
}

void bleCardInfo() {
    wake(kSendCardInfo);
}

void bleDataState() {
    wake(kSendDataState);
}

void bleRequestRoute(const char* callsign) {
    char buf[9] = {};
    snprintf(buf, sizeof buf, "%s", callsign);
    if (s_routeQueue) xQueueSend(s_routeQueue, buf, 0);
    wake(kSendRoutes);
}

bool bleResting() {
    return s_resting;
}

void bleIdlePace(int ms) {
    s_idlePaceMs = uint16_t(ms < 30 ? 30 : ms > 1000 ? 1000 : ms);
    wake(kSendView);  // the sender applies it to the link in use
}

int blePhoneRssi() {
    int8_t rssi = 0;
    if (s_conn == kNoConn || ble_gap_conn_rssi(s_conn, &rssi) != 0) return 0;
    s_lastRssi = rssi;
    return rssi;
}

int bleLinkPaceMs() {
    ble_gap_conn_desc desc;
    if (s_conn == kNoConn || ble_gap_conn_find(s_conn, &desc) != 0) return 0;
    return desc.conn_itvl * 5 / 4;
}

bool bleRadio(int& rateMbit, int& packetBytes) {
    uint8_t tx = 0, rx = 0;
    if (s_conn == kNoConn || ble_gap_read_le_phy(s_conn, &tx, &rx) != 0) return false;
    rateMbit = rx == BLE_GAP_LE_PHY_2M ? 2 : 1;
    packetBytes = s_radioBytes;
    return true;
}

void blePause(bool paused) {
    if (!s_synced) return;
    s_paused = paused;
    if (paused) {
        ble_gap_adv_stop();
        if (s_conn != kNoConn) ble_gap_terminate(s_conn, BLE_ERR_REM_USER_CONN_TERM);
    } else if (s_conn == kNoConn) {
        startAdvertising();
    }
}

void bleForgetPhones() {
    if (!s_synced) return;  // Bluetooth did not start
    ble_store_clear();
    if (s_conn != kNoConn) ble_gap_terminate(s_conn, BLE_ERR_REM_USER_CONN_TERM);
}

uint32_t bleLastTrafficMs() {
    return s_lastTrafficMs;
}

void bleTraffic(uint32_t& packets, uint32_t& bytes) {
    packets = s_rxPackets;
    bytes = s_rxBytes;
}

}  // namespace app
