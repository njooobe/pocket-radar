// Text commands over the USB port: configuration without a phone, and the
// hooks used by the PC tools (key injection, screenshots).
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "app.h"
#include "board/board.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net/net.h"

namespace app {

namespace {

constexpr int kMaxArgs = 8;

const char kHelp[] =
    "Commands:\n"
    "  status                      the state of the device\n"
    "  key <l|r|o|h|b>...          presses keys: left, right, OK, long OK, both sides (in a row: key rro)\n"
    "  shot                        sends the screen (for radarctl.py shot)\n"
    "  wifi list | add <network> <password> | del <network> | clear\n"
    "  place <lat> <lon> [name]    sets the first place\n"
    "  place del <n>               removes place n (counted from 1, as status does)\n"
    "  zoom <0..7>\n"
    "  set <brightness|dim|timeout|off|refresh|units|filter|trails|runways|relief|volume|alerts|phone|place|language> <value>\n"
    "  tz <POSIX string>           time zone, e.g. CET-1CEST,M3.5.0,M10.5.0/3\n"
    "  lcd probe | peek | test | bgr | rgb | invert | flip | offset <x> <y> | reset | save\n"
    "  ble forget | off | on       forgets the paired phones; switches Bluetooth off, or on again\n"
    "  update [install]            new firmware on the card (pocket-radar/firmware.bin): is there one? install it\n"
    "  sound [start|overhead|emergency|preview]   plays a sound\n"
    "  ble pace <ms>               how often the phone is heard when it carries no data (test)\n"
    "  try fast|wifi|away on|off   tests: processor always fast, Wi-Fi off (wifi off),\n"
    "                              as away from home (away on: looks for networks and finds none)\n"
    "  try wifisleep deep|light|none  sleep of the Wi-Fi radio: one beacon in three, every DTIM, never\n"
    "  try wifiwide on|off         double-width channel (HT40) allowed or not: joins the network again\n"
    "  try listen <1-20>           in deep sleep, one beacon in so many is listened to (3): joins again\n"
    "  try adsb.fi|adsb.lol off|on an aircraft service off for a test: it does not answer\n"
    "  try sdkhz <100-40000>       the card's clock in kHz, from its next mount (sd eject, sd mount)\n"
    "  power tasks [seconds]       who keeps the processor awake\n"
    "  power stacks                how much stack each task has never needed\n"
    "  power [raw|test seconds]    how much the processor sleeps, and the estimated draw; a sleep test\n"
    "  sd [ls|log [lines]|free|mount|eject]  the SD card: state, files, log, free space\n"
    "  sd fetch <url> <name> [crc32]  downloads a file into the card's folder (see radarctl.py sd put)\n"
    "  sd check | get              the files of the project's list: reads it, or downloads what is new\n"
    "  sd rm <name>                removes a file from the card's folder\n"
    "  sd test [KB]                writes that much (4096) to a file on the card, reads it back, compares, removes it\n"
    "  sd format yes               erases the whole card and formats it FAT32\n"
    "  buttons [seconds]           checks the key wires: state of the lines, and the presses seen\n"
    "  warnings                    the last warnings, with their time\n"
    "  log <none|error|warn|info|debug>\n"
    "  reset settings              brings the settings back to their first values\n"
    "  reboot\n";

// The screen as text: lines of base64 between two markers. Every line starts
// with '#' so that the receiver can tell it from log output.
void sendScreenshot() {
    State& st = state();
    const size_t bytes = pr::kScreenW * pr::kScreenH * 2;
    auto* copy = static_cast<uint8_t*>(heap_caps_malloc(bytes, MALLOC_CAP_DEFAULT));
    if (!copy) {
        printf("#SHOT ERROR memory\n");
        return;
    }
    {
        std::lock_guard<std::mutex> lock(st.mutex);
        memcpy(copy, st.frame, bytes);
    }
    static const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    flockfile(stdout);  // keep log lines from other tasks out of the dump
    printf("#SHOT BEGIN %d %d rgb565le\n", pr::kScreenW, pr::kScreenH);
    char line[100];
    for (size_t i = 0; i < bytes;) {
        int n = 0;
        line[n++] = '#';
        for (int g = 0; g < 24 && i < bytes; ++g) {
            const uint32_t b0 = copy[i], b1 = i + 1 < bytes ? copy[i + 1] : 0, b2 = i + 2 < bytes ? copy[i + 2] : 0;
            const uint32_t v = (b0 << 16) | (b1 << 8) | b2;
            line[n++] = kB64[v >> 18];
            line[n++] = kB64[(v >> 12) & 63];
            line[n++] = i + 1 < bytes ? kB64[(v >> 6) & 63] : '=';
            line[n++] = i + 2 < bytes ? kB64[v & 63] : '=';
            i += 3;
        }
        line[n++] = '\n';
        // Straight to the driver, waiting for room: nothing may be dropped.
        fflush(stdout);
        usb_serial_jtag_write_bytes(line, size_t(n), pdMS_TO_TICKS(500));
    }
    usb_serial_jtag_wait_tx_done(pdMS_TO_TICKS(500));
    printf("#SHOT END\n");
    funlockfile(stdout);
    heap_caps_free(copy);
}

// What the panel's controller answered when the firmware last asked.
void printProbe() {
    const board::LcdProbe p = board::displayProbe();
    if (!p.answers) {
        printf("panel         does NOT answer (read %02X and %02X): check VCC, GND, CS, SCK, SDA\n", p.idleHigh,
               p.idleLow);
        return;
    }
    if (!p.obeys) {
        printf("panel         answers but does not obey (status %02X -> %02X): check CS, A0, RESET\n",
               p.powerBefore, p.powerAfter);
        return;
    }
    printf("panel         answers (id %02X %02X %02X, status %02X -> %02X)\n", p.id[0], p.id[1], p.id[2],
           p.powerBefore, p.powerAfter);
    if (p.dataLine) printf("  A0 line     ok\n");
    else printf("  A0 line     does NOT work (read %02X instead of 48): check the A0 wire\n", p.dataEcho);
    if (p.spiOk) printf("  over SPI    ok (status %02X, orientation %02X, format %02X)\n", p.spiPower, p.spiMadctl,
                        p.spiColmod);
    else printf("  over SPI    the setup does NOT get through (status %02X, orientation %02X, format %02X)\n",
                p.spiPower, p.spiMadctl, p.spiColmod);
}

// What the report on the card says of the state: read from it by the caller,
// who holds its mutex.
struct CardFacts {
    bool onCard, mapOk, reliefOk;
    uint32_t reliefTiles;
    int reliefLevel;
};
CardFacts cardFacts(State& st) {
    return {st.mapOnCard, st.basemap.ok(), st.relief.ok(), st.relief.tilesRead(), st.relief.levelUsed()};
}

void printCard(const CardFacts& facts) {
    const bool onCard = facts.onCard, mapOk = facts.mapOk;
    const board::SdInfo sd = board::sdInfo();
    switch (sd.state) {
        case board::SdState::Mounted:
            printf("SD card       \"%s\", %u MB\n", sd.name, unsigned(sd.sizeMb));
            break;
        case board::SdState::Unreadable:
            printf("SD card       answers but holds no FAT32: format it FAT32 (exFAT cannot be read)\n");
            break;
        default:
            if (sd.ejected) printf("SD card       ejected: it can be taken out ('sd mount' takes it back)\n");
            else if (sd.answered) printf("SD card       answered at start but cannot be read (error 0x%x)\n", unsigned(sd.error));
            else printf("SD card       none (at start the line read %02X: 01 is a card, FF nobody)\n", sd.firstAnswer);
            break;
    }
    if (onCard) {
        uint32_t size, reads, inMemory;
        cardMapStats(size, reads, inMemory);
        printf("map           from the card (%u KB, %u reads, %u KB in memory)\n", unsigned(size / 1024), unsigned(reads),
               unsigned(inMemory / 1024));
    } else {
        printf("map           %s\n", mapOk ? "built-in" : "missing");
    }
    if (facts.reliefOk) {
        uint32_t size, reads, inMemory;
        cardReliefStats(size, reads, inMemory);
        printf("relief        from the card (%u KB, %u reads, %u KB in memory, %u tiles opened, the last at %d cells a degree)\n",
               unsigned(size / 1024), unsigned(reads), unsigned(inMemory / 1024), unsigned(facts.reliefTiles), facts.reliefLevel);
    } else {
        printf("relief        none: the land is drawn plain\n");
    }
    const uint32_t aircraft = cardAircraftBytes();
    if (aircraft) printf("tables        of aircraft types and airlines, from the card (%u KB in memory)\n", unsigned(aircraft / 1024));
    else printf("tables        none of aircraft types and airlines: no page about the aircraft\n");
    const CardTransfer t = cardFilesProgress();
    if (t.active) {
        printf("from phone    %s: %u%%, %u KB of %u, %u KB/s%s\n", t.name,
               unsigned(t.size ? uint64_t(t.written) * 100 / t.size : 100), unsigned(t.written / 1024),
               unsigned(t.size / 1024), unsigned(t.bytesPerSec / 1024), t.quiet ? " (stalled: the phone sends nothing)" : "");
    }
    const DataDownload d = dataState();
    if (d.active) {
        printf("from Wi-Fi    %u%%, %u KB of %u", unsigned(d.total ? uint64_t(d.done) * 100 / d.total : 0),
               unsigned(d.done / 1024), unsigned(d.total / 1024));
        if (d.fileCount) printf(" (%s, %u of %u)", pr::dataFileInfo(d.file).name, unsigned(d.fileNo), unsigned(d.fileCount));
        printf("\n");
    } else if (d.ended) {
        printf("from Wi-Fi    the files of the list: %s\n", d.ok ? "downloaded" : "failed (see the warnings)");
    }
    static const char* const kNews[] = {"not read", "being read", "nothing new", "new files", "did not come"};
    printf("data list     %s", kNews[size_t(d.news) < 5 ? size_t(d.news) : 0]);
    if (d.news == pr::DataNews::New) printf(": %u KB to download", unsigned((d.newBytes + 1023) / 1024));
    printf("\n");
}

void printCard() {
    CardFacts facts;
    {
        std::lock_guard<std::mutex> lock(state().mutex);
        facts = cardFacts(state());
    }
    printCard(facts);
}

void printStatus() {
    State& st = state();
    const net::WifiState wifi = net::wifiState();
    std::lock_guard<std::mutex> lock(st.mutex);
    const pr::LatLon c = st.ui->center();
    static const char* const kLink[] = {"none", "wifi", "phone"};
    static const char* const kScreen[] = {"map", "detail", "menu", "info", "card", "move", "look", "aircraft", "route"};  // as in Ui::Screen
    printf("version       %s\n", version());
    printf("link          %s\n", kLink[int(sourcesLink())]);
    static const char* const kSleep[] = {"deep sleep", "light sleep", "no sleep"};
    char channel[24] = "", sleep[40];
    if (wifi.channel) snprintf(channel, sizeof channel, ", channel %u%s", unsigned(wifi.channel), wifi.wide ? " wide" : "");
    snprintf(sleep, sizeof sleep, "%s", kSleep[int(net::wifiSleep()) % 3]);
    if (net::wifiSleep() == net::WifiSleep::Deep && net::wifiListen() != 3) {
        snprintf(sleep, sizeof sleep, "deep sleep, one beacon in %d", net::wifiListen());
    }
    printf("wifi          %s%s %s %d dBm%s, %s\n", wifi.connected ? "connected " : wifi.connecting ? "joining " : "off ",
           wifi.ssid, wifi.ip, wifi.rssi, channel, sleep);
    uint32_t blePackets, bleBytes;
    bleTraffic(blePackets, bleBytes);
    char link[72] = "";
    int rateMbit, packetBytes;
    if (bleLinkPaceMs() && bleRadio(rateMbit, packetBytes)) {
        snprintf(link, sizeof link, " (%d dBm, every %d ms, %d Mbit/s, radio packets of %d bytes)", blePhoneRssi(),
                 bleLinkPaceMs(), rateMbit, packetBytes);
    }
    printf("phone         %s%s%s, %u packets received (%u bytes)\n",
           blePhoneReady() ? "connected" : bleResting() ? "not needed: Bluetooth resting" : "not connected", link,
           sourcesWantPhoneTraffic() ? " (aircraft asked for)" : "", unsigned(blePackets), unsigned(bleBytes));
    printf("aircraft      %d%s, data %u s old\n", st.traffic.count(), st.hasData ? "" : " (no data)",
           st.hasData ? unsigned((nowMs() - st.lastDataMs) / 1000) : 0u);
    {
        net::ServiceInfo services[4];
        const int n = net::adsbServices(services, 4);
        printf("services     ");
        for (int i = 0; i < n; ++i) {
            const net::ServiceInfo& s = services[i];
            const unsigned min = unsigned((s.restingSec + 59) / 60);
            char why[48] = "";
            if (s.pretendDown) snprintf(why, sizeof why, " (off for a test)");
            else if (s.restingSec >= 3600) snprintf(why, sizeof why, " (left alone %u h %02u min more)", min / 60, min % 60);
            else if (s.restingSec) snprintf(why, sizeof why, " (left alone %u s more)", unsigned(s.restingSec));
            printf("%s %s%s%s", i ? "," : "", s.name, s.inUse ? " in use" : "", why);
        }
        printf("\n");
    }
    printf("view          %.4f %.4f zoom %d (%g km), radius %.0f km\n", c.lat, c.lon, st.settings.zoom,
           double(pr::zoomWidthKm(st.settings.zoom)), double(st.ui->queryRadiusKm()));
    printf("screen        %s, selected %06X, display %s\n", kScreen[int(st.ui->screen())],
           unsigned(st.ui->selected()), st.ui->displayOn() ? "on" : "off");
    printf("settings      brightness %d%% (now %d%%), dim after %d s, sleep after %d s, off after %d s, refresh %d s, "
           "filter %d, trails %d, runways %d, relief %d, units %d, volume %d%%, language %s\n",
           st.settings.brightness, st.ui->backlightNow(), st.settings.dimAfterSec, st.settings.screenTimeoutSec,
           st.settings.offAfterSec,
           st.settings.refreshSec, int(st.settings.filter), int(st.settings.trails), int(st.settings.runways), int(st.settings.relief),
           int(st.settings.units),
           st.settings.volume,
           pr::languageName(st.settings.language));
    const char* moved = st.ui->moved() ? ", the map moved away with the keys" : "";
    if (st.settings.activePlace == pr::Settings::kFollowPhone) {
        printf("place         follows the phone%s\n", moved);
    } else {
        printf("place         %d of %d (%s)%s\n", st.settings.activePlace + 1, st.settings.placeCount,
               st.settings.placeCount ? st.settings.places[st.settings.activePlace % pr::Settings::kMaxPlaces].name : "-",
               moved);
    }
    printf("bluetooth     %s\n", st.settings.phoneAlways ? "always on" : "only when the phone is needed");
    printf("drawing       last %.1f ms, longest since last asked %.1f ms\n", st.drawLastUs / 1000.0,
           st.drawMaxUs / 1000.0);
    st.drawMaxUs = 0;
    printProbe();
    printCard(cardFacts(st));
    if (const int mv = board::batteryMillivolts(); mv < 0) {
        printf("battery       not measured (no pin set: PR_BATTERY_PIN)\n");
    } else if (const int pct = board::batteryPercent(); pct < 0) {
        printf("battery       none found (%d mV on the divider)\n", mv);
    } else {
        printf("battery       %d%% (%d mV)\n", pct, mv);
    }
    printf("clock         %s\n", net::clockValid() ? "set" : "not set");
    printf("memory        %u internal, %u external, lowest %u\n",
           unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
           unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
           unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)));
}

void cmdWifi(int argc, char** argv) {
    State& st = state();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (argc >= 2 && !strcmp(argv[1], "add") && argc >= 3) {
        const char* ssid = argv[2];
        const char* pass = argc >= 4 ? argv[3] : "";
        if (strlen(ssid) > 32 || strlen(pass) > 64) {
            printf("name or password too long\n");
            return;
        }
        int slot = -1;
        for (int i = 0; i < st.wifiCount; ++i) {
            if (!strcmp(st.wifi[i].ssid, ssid)) slot = i;
        }
        if (slot < 0) {
            if (st.wifiCount == storage::kMaxWifi) {
                printf("the list is full (%d networks): delete one\n", storage::kMaxWifi);
                return;
            }
            slot = st.wifiCount++;
        }
        snprintf(st.wifi[slot].ssid, sizeof st.wifi[slot].ssid, "%s", ssid);
        snprintf(st.wifi[slot].password, sizeof st.wifi[slot].password, "%s", pass);
        wifiListChanged();
        printf("ok\n");
    } else if (argc >= 3 && !strcmp(argv[1], "del")) {
        for (int i = 0; i < st.wifiCount; ++i) {
            if (!strcmp(st.wifi[i].ssid, argv[2])) {
                for (int k = i; k + 1 < st.wifiCount; ++k) st.wifi[k] = st.wifi[k + 1];
                --st.wifiCount;
                wifiListChanged();
                printf("ok\n");
                return;
            }
        }
        printf("no such network in the list\n");
    } else if (argc >= 2 && !strcmp(argv[1], "clear")) {
        st.wifiCount = 0;
        wifiListChanged();
        printf("ok\n");
    } else {
        for (int i = 0; i < st.wifiCount; ++i) printf("%d  %s\n", i + 1, st.wifi[i].ssid);
        if (st.wifiCount == 0) printf("no network saved\n");
    }
}

void cmdLcd(int argc, char** argv) {
    State& st = state();
    const char* sub = argc >= 2 ? argv[1] : "";
    if (!strcmp(sub, "probe")) {
        // Reset the panel, ask it again, initialise it again: after moving a wire.
        {
            std::lock_guard<std::mutex> lock(st.mutex);
            st.lcdReinit = true;
        }
        for (int i = 0; i < 40; ++i) {  // the display task does it between two frames
            vTaskDelay(pdMS_TO_TICKS(100));
            std::lock_guard<std::mutex> lock(st.mutex);
            if (!st.lcdReinit) break;
        }
        printProbe();
        return;
    }
    if (!strcmp(sub, "peek")) {
        // The panel as it is now, without resetting it.
        {
            std::lock_guard<std::mutex> lock(st.mutex);
            st.lcdPeek = true;
        }
        for (int i = 0; i < 40; ++i) {
            vTaskDelay(pdMS_TO_TICKS(100));
            std::lock_guard<std::mutex> lock(st.mutex);
            if (!st.lcdPeek) break;
        }
        const board::LcdPeek k = board::displayPeekResult();
        printf("status %02X (9C = awake and on), orientation %02X, format %02X\n", k.power, k.madctl, k.colmod);
        for (int i = 0; i < board::LcdPeek::kPixels; ++i) {
            const uint16_t c = k.sent[i];
            printf("pixel %3d,%3d  sent %02X %02X %02X  in the panel %02X | %02X %02X %02X %02X\n", k.x[i], k.y[i],
                   (c >> 8) & 0xF8, (c >> 3) & 0xFC, (c << 3) & 0xF8, k.raw[i][0], k.raw[i][1], k.raw[i][2],
                   k.raw[i][3], k.raw[i][4]);
        }
        return;
    }
    std::lock_guard<std::mutex> lock(st.mutex);
    board::LcdConfig& cfg = st.lcd;
    if (!strcmp(sub, "test")) {
        st.testPattern = !st.testPattern;
        st.ui->invalidate();
    } else if (!strcmp(sub, "bgr")) cfg.bgr = true;
    else if (!strcmp(sub, "rgb")) cfg.bgr = false;
    else if (!strcmp(sub, "invert")) cfg.invert = !cfg.invert;
    else if (!strcmp(sub, "flip")) cfg.flip = !cfg.flip;
    else if (!strcmp(sub, "offset") && argc >= 4) {
        cfg.offsetX = int8_t(atoi(argv[2]));
        cfg.offsetY = int8_t(atoi(argv[3]));
    } else if (!strcmp(sub, "reset")) {
        cfg = board::lcdDefaults();
    } else if (!strcmp(sub, "save")) {
        storage::saveBlob("lcd", &cfg, sizeof cfg);
        printf("saved\n");
    }
    st.lcdChanged = true;  // the display task applies it: only that task talks to the panel
    printf("lcd: %s invert=%d flip=%d offset=%d,%d%s\n", cfg.bgr ? "bgr" : "rgb", cfg.invert, cfg.flip,
           cfg.offsetX, cfg.offsetY, st.testPattern ? " (test pattern)" : "");
}

// Watches the three key lines for a while and counts the presses on each,
// before any debouncing: tells a dead line from a key that works.
void cmdButtons(int argc, char** argv) {
    static const char* const kName[] = {"left", "middle", "right"};
    static const char* const kState[] = {"held low (pressed, or shorted to GND)", "free", "held high"};
    for (int i = 0; i < 3; ++i) {
        printf("key %-6s GPIO %-2d line %s\n", kName[i], board::buttonPin(i), kState[board::buttonLineState(i) + 1]);
    }
    int seconds = argc >= 2 ? atoi(argv[1]) : 10;
    if (seconds < 1) seconds = 1;
    if (seconds > 60) seconds = 60;
    printf("press the keys: watching for %d seconds\n", seconds);
    fflush(stdout);
    int presses[3] = {};
    bool down[3] = {};
    for (int t = 0; t < seconds * 200; ++t) {
        for (int i = 0; i < 3; ++i) {
            const bool now = board::buttonRawDown(i);
            if (now && !down[i]) {
                ++presses[i];
                printf("  %s (GPIO %d)\n", kName[i], board::buttonPin(i));
                fflush(stdout);
            }
            down[i] = now;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    for (int i = 0; i < 3; ++i) printf("key %-6s %d contacts\n", kName[i], presses[i]);
}

void cmdCard(int argc, char** argv) {
    const char* sub = argc >= 2 ? argv[1] : "";
    if (!strcmp(sub, "ls")) {
        cardList();
    } else if (!strcmp(sub, "log")) {
        cardPrintLog(argc >= 3 ? atoi(argv[2]) : 40);
    } else if (!strcmp(sub, "fetch") && argc >= 4) {
        printf("%s\n", cardFetch(argv[2], argv[3], argc >= 5 ? argv[4] : "") ? "ok" : "failed");
    } else if (!strcmp(sub, "check") || !strcmp(sub, "get")) {
        // The files of the project's list, as from the menu: "sd" then says how it goes.
        const bool started = sub[0] == 'c' ? dataCheckStart() : dataGetStart();
        printf("%s\n", started ? "started" : "busy: something else is going on");
    } else if (!strcmp(sub, "rm") && argc >= 3) {
        printf("%s\n", cardRemove(argv[2]) ? "ok" : "not there, or it cannot be removed");
    } else if (!strcmp(sub, "test")) {
        cardTest(argc >= 3 ? uint32_t(atoi(argv[2])) : 4096);
    } else if (!strcmp(sub, "free")) {
        uint32_t freeMb;
        if (board::sdFreeMb(freeMb)) printf("%u MB free\n", unsigned(freeMb));
        else printf("no card mounted\n");
    } else if (!strcmp(sub, "mount") || !strcmp(sub, "eject")) {
        cardRequest(sub[0] == 'm' ? CardRequest::Look : CardRequest::Eject, 5000);
        printCard();
    } else if (!strcmp(sub, "format")) {
        if (argc < 3 || strcmp(argv[2], "yes") != 0) {
            printf("erases everything on the card: to do it, 'sd format yes'\n");
            return;
        }
        const uint32_t t0 = nowMs();
        const bool done = cardRequest(CardRequest::Format, 120000);  // a large card takes a while
        bool ok;
        {
            std::lock_guard<std::mutex> lock(state().mutex);
            ok = done && state().cardFormatted;
        }
        printf("%s in %u s\n", ok ? "formatted" : "format failed", unsigned((nowMs() - t0) / 1000));
        printCard();
    } else {
        printCard();
    }
}

void cmdSet(int argc, char** argv) {
    if (argc < 3) {
        printf("usage: set <brightness|dim|timeout|off|refresh|units|filter|trails|runways|relief|volume|alerts|phone|place|language> <value>\n");
        return;
    }
    State& st = state();
    std::lock_guard<std::mutex> lock(st.mutex);
    const int v = atoi(argv[2]);
    if (!strcmp(argv[1], "brightness")) st.settings.brightness = uint8_t(v);
    else if (!strcmp(argv[1], "dim")) st.settings.dimAfterSec = uint16_t(v);  // seconds without keys; 0 = never
    else if (!strcmp(argv[1], "timeout")) st.settings.screenTimeoutSec = uint16_t(v);
    else if (!strcmp(argv[1], "off")) st.settings.offAfterSec = uint16_t(v);  // seconds without keys; 0 = never
    else if (!strcmp(argv[1], "refresh")) st.settings.refreshSec = uint8_t(v);
    else if (!strcmp(argv[1], "units")) st.settings.units = pr::Units(v);
    else if (!strcmp(argv[1], "filter")) st.settings.filter = pr::Filter(v);
    else if (!strcmp(argv[1], "trails")) st.settings.trails = pr::Trails(v);  // 0 selected, 1 a tail for all, 2 radar style
    else if (!strcmp(argv[1], "runways")) st.settings.runways = pr::Runways(v);  // 0 off, 1 on, 2 with the lines aircraft land along
    else if (!strcmp(argv[1], "relief")) st.settings.relief = pr::ReliefStyle(v);  // 0 off, 1 shaded, 2 tinted too
    else if (!strcmp(argv[1], "volume")) st.settings.volume = uint8_t(v);
    else if (!strcmp(argv[1], "phone")) st.settings.phoneAlways = v != 0;  // 1: Bluetooth always on
    else if (!strcmp(argv[1], "place")) st.settings.activePlace = uint8_t(v);  // index from 0; 255 = follow the phone
    else if (!strcmp(argv[1], "language")) st.settings.language = pr::Language(v);  // 0 English, 1 Italian
    else if (!strcmp(argv[1], "alerts")) {  // bits: 1 close, 2 emergency
        st.settings.alertOverhead = v & 1;
        st.settings.alertEmergency = v & 2;
    }
    else {
        printf("unknown setting\n");
        return;
    }
    settingsApplied();
    printf("ok\n");
}

void run(int argc, char** argv) {
    State& st = state();
    const char* cmd = argv[0];
    if (!strcmp(cmd, "help") || !strcmp(cmd, "?")) {
        fputs(kHelp, stdout);
    } else if (!strcmp(cmd, "status")) {
        printStatus();
    } else if (!strcmp(cmd, "key")) {
        for (int i = 1; i < argc; ++i) {
            for (const char* p = argv[i]; *p; ++p) {
                switch (tolower(static_cast<unsigned char>(*p))) {
                    case 'l': board::buttonsInject(board::Input::Left); break;
                    case 'r': board::buttonsInject(board::Input::Right); break;
                    case 'o': board::buttonsInject(board::Input::Ok); break;
                    case 'h': board::buttonsInject(board::Input::OkLong); break;
                    case 'b': board::buttonsInject(board::Input::Sides); break;
                    default: break;
                }
                vTaskDelay(pdMS_TO_TICKS(60));  // let the interface take them one by one
            }
        }
        printf("ok\n");
    } else if (!strcmp(cmd, "shot")) {
        sendScreenshot();
    } else if (!strcmp(cmd, "wifi")) {
        cmdWifi(argc, argv);
    } else if (!strcmp(cmd, "place") && argc == 3 && !strcmp(argv[1], "del")) {
        std::lock_guard<std::mutex> lock(st.mutex);
        pr::Settings& s = st.settings;
        const int n = atoi(argv[2]) - 1;
        if (n < 0 || n >= s.placeCount || s.placeCount == 1) {
            printf("no place %s, or it is the only one\n", argv[2]);
        } else {
            for (int i = n; i + 1 < s.placeCount; ++i) s.places[i] = s.places[i + 1];
            --s.placeCount;
            if (s.activePlace != pr::Settings::kFollowPhone && s.activePlace >= n) {
                s.activePlace = s.activePlace == n ? 0 : s.activePlace - 1;
            }
            settingsApplied();
            printf("ok\n");
        }
    } else if (!strcmp(cmd, "place") && argc >= 3) {
        std::lock_guard<std::mutex> lock(st.mutex);
        pr::Place& p = st.settings.places[0];
        p.pos = {atof(argv[1]), atof(argv[2])};
        snprintf(p.name, sizeof p.name, "%s", argc >= 4 ? argv[3] : "PLACE");
        if (st.settings.placeCount == 0) st.settings.placeCount = 1;
        st.settings.activePlace = 0;
        settingsApplied();
        printf("ok\n");
    } else if (!strcmp(cmd, "zoom") && argc >= 2) {
        std::lock_guard<std::mutex> lock(st.mutex);
        st.settings.zoom = uint8_t(atoi(argv[1]));
        settingsApplied();
        printf("ok\n");
    } else if (!strcmp(cmd, "set")) {
        cmdSet(argc, argv);
    } else if (!strcmp(cmd, "tz") && argc >= 2) {
        std::lock_guard<std::mutex> lock(st.mutex);
        snprintf(st.settings.timezone, sizeof st.settings.timezone, "%s", argv[1]);
        settingsApplied();
        printf("ok\n");
    } else if (!strcmp(cmd, "lcd")) {
        cmdLcd(argc, argv);
    } else if (!strcmp(cmd, "ble") && argc >= 2 && !strcmp(argv[1], "forget")) {
        bleForgetPhones();
        printf("ok\n");
    } else if (!strcmp(cmd, "ble") && argc >= 2 && (!strcmp(argv[1], "off") || !strcmp(argv[1], "on"))) {
        blePause(!strcmp(argv[1], "off"));
        printf("ok\n");
    } else if (!strcmp(cmd, "ble") && argc >= 3 && !strcmp(argv[1], "pace")) {
        bleIdlePace(atoi(argv[2]));
        printf("ok\n");
    } else if (!strcmp(cmd, "try") && argc >= 3) {
        // Switches for telling which saving disturbs what. Not stored.
        const bool on = !strcmp(argv[2], "on");
        if (!strcmp(argv[1], "fast")) powerHoldFast(on);
        else if (!strcmp(argv[1], "wifisleep")) {
            net::wifiSetSleep(!strcmp(argv[2], "none") ? net::WifiSleep::None
                              : !strcmp(argv[2], "light") || !strcmp(argv[2], "off") ? net::WifiSleep::Light
                                                                                      : net::WifiSleep::Deep);
        }
        else if (!strcmp(argv[1], "wifi")) net::wifiPause(!on);
        else if (!strcmp(argv[1], "away")) net::wifiPretendAway(on);  // as away from home: scans, finds nothing
        else if (!strcmp(argv[1], "wifiwide")) net::wifiSetWide(on);   // double-width channel allowed (rejoins)
        else if (!strcmp(argv[1], "listen")) net::wifiSetListen(atoi(argv[2]));  // beacons per wake (rejoins)
        else if (!strcmp(argv[1], "sdkhz")) board::sdSetSpeedKhz(atoi(argv[2]));  // the card's clock, from the next mount
        else if (net::adsbPretendDown(argv[1], !on)) {}                // an aircraft service that does not answer
        else printf("try fast|wifi|away|wifiwide|adsb.fi|adsb.lol on|off, wifisleep deep|light|none, listen 1-20, sdkhz 100-40000\n");
        printf("ok\n");
    } else if (!strcmp(cmd, "sound")) {
        const char* which = argc >= 2 ? argv[1] : "start";
        soundPlay(!strcmp(which, "overhead") ? Chime::Overhead : !strcmp(which, "emergency") ? Chime::Emergency
                  : !strcmp(which, "preview") ? Chime::Preview : Chime::Start);
        printf("%s\n", soundFitted() ? "ok (heard if the volume is not 0 and the amplifier is wired)"
                                     : "this firmware was built without a speaker");
    } else if (!strcmp(cmd, "update")) {
        char v[40];
        if (argc >= 2 && !strcmp(argv[1], "install")) {
            printf("%s\n", updateStart() ? "installing: the device restarts at the end"
                                         : "nothing to install (it takes a pocket-radar/firmware.bin other than the running one)");
        } else {
            updatePrint();
            if (updateAvailable(v, sizeof v)) {
                printf("on the card   %s, not the running one: 'update install' installs it\n", v);
            } else {
                printf("on the card   no firmware to install\n");
            }
        }
    } else if (!strcmp(cmd, "power")) {
        if (argc >= 3 && !strcmp(argv[1], "test")) {
            powerTest(atoi(argv[2]));
            printf("sleep test started: the USB port is silent while it lasts, then 'power' gives the result\n");
        } else if (argc >= 2 && !strcmp(argv[1], "stacks")) {
            powerStacks();
        } else if (argc >= 2 && !strcmp(argv[1], "tasks")) {
            powerTasks(argc >= 3 ? atoi(argv[2]) : 5);
        } else {
            powerPrint(argc >= 2 && !strcmp(argv[1], "raw"));
        }
    } else if (!strcmp(cmd, "sd")) {
        cmdCard(argc, argv);
    } else if (!strcmp(cmd, "buttons")) {
        cmdButtons(argc, argv);
    } else if (!strcmp(cmd, "warnings")) {
        journalPrint();
    } else if (!strcmp(cmd, "log") && argc >= 2) {
        static const char* const kNames[] = {"none", "error", "warn", "info", "debug"};
        for (int i = 0; i < 5; ++i) {
            if (!strcmp(argv[1], kNames[i])) esp_log_level_set("*", esp_log_level_t(i));
        }
        printf("ok\n");
    } else if (!strcmp(cmd, "reset") && argc >= 2 && !strcmp(argv[1], "settings")) {
        std::lock_guard<std::mutex> lock(st.mutex);
        st.settings.setDefaults();
        settingsApplied();
        printf("ok\n");
    } else if (!strcmp(cmd, "reboot")) {
        {
            std::lock_guard<std::mutex> lock(st.mutex);
            settingsFlush();  // a change made in the last seconds must not be lost
        }
        printf("restarting\n");
        fflush(stdout);
        vTaskDelay(pdMS_TO_TICKS(100));
        esp_restart();
    } else {
        printf("unknown command: type help\n");
    }
}

// Splits a line into words; double quotes keep spaces inside a word. -1 when
// there are more than kMaxArgs: the command would do only part of what was asked.
int split(char* line, char** argv) {
    int argc = 0;
    char* p = line;
    while (*p) {
        while (*p == ' ' || *p == '\t') ++p;
        if (!*p) break;
        if (argc == kMaxArgs) return -1;
        if (*p == '"') {
            argv[argc++] = ++p;
            while (*p && *p != '"') ++p;
        } else {
            argv[argc++] = p;
            while (*p && *p != ' ' && *p != '\t') ++p;
        }
        if (*p) *p++ = 0;
    }
    return argc;
}

void task(void*) {
    char line[200];
    size_t n = 0;
    for (;;) {
        char c;
        if (usb_serial_jtag_read_bytes(&c, 1, portMAX_DELAY) != 1) continue;
        if (c == '\r' || c == '\n') {
            line[n] = 0;
            n = 0;
            char* argv[kMaxArgs];
            const int argc = split(line, argv);
            if (argc != 0) {
                if (argc > 0) run(argc, argv);
                else printf("too many words: at most %d (keys can also be written together: key rro)\n", kMaxArgs);
                printf("#DONE\n");  // lets the PC tools know the answer is complete
                fflush(stdout);
            }
        } else if (n + 1 < sizeof line) {
            line[n++] = c;
        }
    }
}

}  // namespace

void consoleInit() {
    usb_serial_jtag_driver_config_t cfg = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    cfg.rx_buffer_size = 1024;
    cfg.tx_buffer_size = 4096;
    if (usb_serial_jtag_driver_install(&cfg) != ESP_OK) return;
    usb_serial_jtag_vfs_use_driver();
    xTaskCreate(task, "console", 6144, nullptr, 2, nullptr);
}

}  // namespace app
