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
    "Comandi:\n"
    "  status                      stato del dispositivo\n"
    "  key <l|r|o|h>...            preme i tasti: sinistra, destra, OK, OK lungo\n"
    "  shot                        invia lo schermo (per tools/devshot)\n"
    "  wifi list | add <rete> <password> | del <rete> | clear\n"
    "  place <lat> <lon> [nome]    imposta il primo luogo\n"
    "  zoom <0..5>\n"
    "  set <brightness|dim|timeout|refresh|units|filter|volume|alerts|phone|place|language> <valore>\n"
    "  tz <stringa POSIX>          fuso orario, es. CET-1CEST,M3.5.0,M10.5.0/3\n"
    "  lcd probe | peek | test | bgr | rgb | invert | flip | offset <x> <y> | reset | save\n"
    "  ble forget | off | on       dimentica i telefoni abbinati; spegne o riaccende il Bluetooth\n"
    "  update [install]            firmware nuovo sulla scheda (pocket-radar/firmware.bin): c'è? installalo\n"
    "  sound [start|overhead|emergency|preview]   fa sentire un suono\n"
    "  ble pace <ms>               ogni quanto si sente il telefono quando non porta dati (prova)\n"
    "  try fast|wifi|away on|off   prove: processore sempre veloce, Wi-Fi spento (wifi off),\n"
    "                              come fuori casa (away on: cerca le reti e non le trova)\n"
    "  try wifisleep deep|light|none  sonno della radio Wi-Fi: un segnale su tre, ogni DTIM, mai\n"
    "  try wifiwide on|off         canale doppio (HT40) permesso o no: si ricollega alla rete\n"
    "  try adsb.fi|adsb.lol off|on un servizio degli aerei spento per prova: non risponde\n"
    "  power tasks [secondi]       chi tiene sveglio il processore\n"
    "  power [raw|test secondi]    quanto dorme il processore e stima del consumo; prova di sonno\n"
    "  sd [ls|log [righe]|free|mount|eject]  la scheda SD: stato, file, registro, spazio\n"
    "  sd fetch <url> <nome> [crc32]  scarica un file nella cartella della scheda (vedi radarctl.py sd put)\n"
    "  sd rm <nome>                toglie un file dalla cartella della scheda\n"
    "  sd format si                cancella tutta la scheda e la riformatta FAT32\n"
    "  buttons [secondi]           controlla i fili dei tasti: stato delle linee e pressioni viste\n"
    "  warnings                    gli ultimi avvisi, con l'ora\n"
    "  log <none|error|warn|info|debug>\n"
    "  reset settings              riporta le impostazioni ai valori iniziali\n"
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
        printf("pannello      NON risponde (letto %02X e %02X): controlla VCC, GND, CS, SCK, SDA\n", p.idleHigh,
               p.idleLow);
        return;
    }
    if (!p.obeys) {
        printf("pannello      risponde ma non esegue i comandi (stato %02X -> %02X): controlla CS, A0, RESET\n",
               p.powerBefore, p.powerAfter);
        return;
    }
    printf("pannello      risponde (id %02X %02X %02X, stato %02X -> %02X)\n", p.id[0], p.id[1], p.id[2],
           p.powerBefore, p.powerAfter);
    if (p.dataLine) printf("  linea A0    ok\n");
    else printf("  linea A0    NON funziona (letto %02X invece di 48): controlla il filo A0\n", p.dataEcho);
    if (p.spiOk) printf("  via SPI     ok (stato %02X, orientamento %02X, formato %02X)\n", p.spiPower, p.spiMadctl,
                        p.spiColmod);
    else printf("  via SPI     l'inizializzazione NON arriva (stato %02X, orientamento %02X, formato %02X)\n",
                p.spiPower, p.spiMadctl, p.spiColmod);
}

// `onCard`, `mapOk`: read from the state by the caller, who holds its mutex or not.
void printCard(bool onCard, bool mapOk) {
    const board::SdInfo sd = board::sdInfo();
    switch (sd.state) {
        case board::SdState::Mounted:
            printf("scheda SD     \"%s\", %u MB\n", sd.name, unsigned(sd.sizeMb));
            break;
        case board::SdState::Unreadable:
            printf("scheda SD     risponde ma non è FAT32: va formattata FAT32 (exFAT non si legge)\n");
            break;
        default:
            if (sd.ejected) printf("scheda SD     smontata: si può togliere ('sd mount' per riprenderla)\n");
            else if (sd.answered) printf("scheda SD     ha risposto all'accensione ma non si lascia leggere (errore 0x%x)\n", unsigned(sd.error));
            else printf("scheda SD     assente (all'accensione ha risposto %02X: 01 è una scheda, FF nessuno)\n", sd.firstAnswer);
            break;
    }
    if (onCard) {
        uint32_t size, reads, inMemory;
        cardMapStats(size, reads, inMemory);
        printf("mappa         dalla scheda (%u KB, %u letture, %u KB in memoria)\n", unsigned(size / 1024), unsigned(reads),
               unsigned(inMemory / 1024));
    } else {
        printf("mappa         %s\n", mapOk ? "quella interna" : "assente");
    }
    const CardTransfer t = cardFilesProgress();
    if (t.active) {
        printf("dal telefono  %s: %u%%, %u KB di %u, %u KB/s%s\n", t.name,
               unsigned(t.size ? uint64_t(t.written) * 100 / t.size : 100), unsigned(t.written / 1024),
               unsigned(t.size / 1024), unsigned(t.bytesPerSec / 1024), t.quiet ? " (fermo: il telefono non manda)" : "");
    }
}

void printCard() {
    bool onCard, mapOk;
    {
        std::lock_guard<std::mutex> lock(state().mutex);
        onCard = state().mapOnCard;
        mapOk = state().basemap.ok();
    }
    printCard(onCard, mapOk);
}

void printStatus() {
    State& st = state();
    const net::WifiState wifi = net::wifiState();
    std::lock_guard<std::mutex> lock(st.mutex);
    const pr::LatLon c = st.ui->center();
    static const char* const kLink[] = {"nessuno", "wifi", "telefono"};
    static const char* const kScreen[] = {"mappa", "dettaglio", "menu", "info"};
    printf("versione      %s\n", version());
    printf("collegamento  %s\n", kLink[int(sourcesLink())]);
    static const char* const kSleep[] = {"sonno profondo", "sonno leggero", "senza sonno"};
    char channel[24] = "";
    if (wifi.channel) snprintf(channel, sizeof channel, ", canale %u%s", unsigned(wifi.channel), wifi.wide ? " largo" : "");
    printf("wifi          %s%s %s %d dBm%s, %s\n", wifi.connected ? "connesso " : wifi.connecting ? "in corso " : "spento ",
           wifi.ssid, wifi.ip, wifi.rssi, channel, kSleep[int(net::wifiSleep()) % 3]);
    uint32_t blePackets, bleBytes;
    bleTraffic(blePackets, bleBytes);
    char link[72] = "";
    int rateMbit, packetBytes;
    if (bleLinkPaceMs() && bleRadio(rateMbit, packetBytes)) {
        snprintf(link, sizeof link, " (%d dBm, ogni %d ms, %d Mbit/s, pacchetti radio da %d byte)", blePhoneRssi(),
                 bleLinkPaceMs(), rateMbit, packetBytes);
    }
    printf("telefono      %s%s%s, ricevuti %u pacchetti (%u byte)\n",
           blePhoneReady() ? "collegato" : bleResting() ? "non serve: Bluetooth a riposo" : "assente", link,
           sourcesWantPhoneTraffic() ? " (richiesti i dati)" : "", unsigned(blePackets), unsigned(bleBytes));
    printf("aerei         %d%s, dati di %u s fa\n", st.traffic.count(), st.hasData ? "" : " (nessun dato)",
           st.hasData ? unsigned((nowMs() - st.lastDataMs) / 1000) : 0u);
    {
        net::ServiceInfo services[4];
        const int n = net::adsbServices(services, 4);
        printf("servizi      ");
        for (int i = 0; i < n; ++i) {
            const net::ServiceInfo& s = services[i];
            const unsigned min = unsigned((s.restingSec + 59) / 60);
            char why[48] = "";
            if (s.pretendDown) snprintf(why, sizeof why, " (spento per prova)");
            else if (s.restingSec >= 3600) snprintf(why, sizeof why, " (lasciato stare ancora %u h %02u min)", min / 60, min % 60);
            else if (s.restingSec) snprintf(why, sizeof why, " (lasciato stare ancora %u s)", unsigned(s.restingSec));
            printf("%s %s%s%s", i ? "," : "", s.name, s.inUse ? " in uso" : "", why);
        }
        printf("\n");
    }
    printf("vista         %.4f %.4f zoom %d (%g km), raggio %.0f km\n", c.lat, c.lon, st.settings.zoom,
           double(pr::zoomWidthKm(st.settings.zoom)), double(st.ui->queryRadiusKm()));
    printf("schermata     %s, selezione %06X, display %s\n", kScreen[int(st.ui->screen())],
           unsigned(st.ui->selected()), st.ui->displayOn() ? "acceso" : "spento");
    printf("impostazioni  luminosità %d%% (ora %d%%), attenua dopo %d s, riposo %d s, aggiornamento %d s, filtro %d, "
           "unità %d, volume %d%%, lingua %s\n",
           st.settings.brightness, st.ui->backlightNow(), st.settings.dimAfterSec, st.settings.screenTimeoutSec,
           st.settings.refreshSec, int(st.settings.filter), int(st.settings.units), st.settings.volume,
           pr::languageName(st.settings.language));
    if (st.settings.activePlace == pr::Settings::kFollowPhone) {
        printf("luogo         segue il telefono\n");
    } else {
        printf("luogo         %d di %d (%s)\n", st.settings.activePlace + 1, st.settings.placeCount,
               st.settings.placeCount ? st.settings.places[st.settings.activePlace % pr::Settings::kMaxPlaces].name : "-");
    }
    printf("bluetooth     %s\n", st.settings.phoneAlways ? "sempre acceso" : "solo quando serve il telefono");
    printf("disegno       ultimo %.1f ms, il più lungo dall'ultima domanda %.1f ms\n", st.drawLastUs / 1000.0,
           st.drawMaxUs / 1000.0);
    st.drawMaxUs = 0;
    printProbe();
    printCard(st.mapOnCard, st.basemap.ok());
    printf("batteria      %d%% (%d mV)\n", board::batteryPercent(), board::batteryMillivolts());
    printf("ora           %s\n", net::clockValid() ? "valida" : "non impostata");
    printf("memoria       %u interna, %u esterna, minimo %u\n",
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
            printf("nome o password troppo lunghi\n");
            return;
        }
        int slot = -1;
        for (int i = 0; i < st.wifiCount; ++i) {
            if (!strcmp(st.wifi[i].ssid, ssid)) slot = i;
        }
        if (slot < 0) {
            if (st.wifiCount == storage::kMaxWifi) {
                printf("elenco pieno (%d reti): cancellane una\n", storage::kMaxWifi);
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
        printf("rete non in elenco\n");
    } else if (argc >= 2 && !strcmp(argv[1], "clear")) {
        st.wifiCount = 0;
        wifiListChanged();
        printf("ok\n");
    } else {
        for (int i = 0; i < st.wifiCount; ++i) printf("%d  %s\n", i + 1, st.wifi[i].ssid);
        if (st.wifiCount == 0) printf("nessuna rete salvata\n");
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
        printf("stato %02X (9C = sveglio e acceso), orientamento %02X, formato %02X\n", k.power, k.madctl, k.colmod);
        for (int i = 0; i < board::LcdPeek::kPixels; ++i) {
            const uint16_t c = k.sent[i];
            printf("pixel %3d,%3d  inviato %02X %02X %02X  nel pannello %02X | %02X %02X %02X %02X\n", k.x[i], k.y[i],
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
        printf("salvato\n");
    }
    st.lcdChanged = true;  // the display task applies it: only that task talks to the panel
    printf("lcd: %s invert=%d flip=%d offset=%d,%d%s\n", cfg.bgr ? "bgr" : "rgb", cfg.invert, cfg.flip,
           cfg.offsetX, cfg.offsetY, st.testPattern ? " (immagine di prova)" : "");
}

// Watches the three key lines for a while and counts the presses on each,
// before any debouncing: tells a dead line from a key that works.
void cmdButtons(int argc, char** argv) {
    static const char* const kName[] = {"sinistro", "centrale", "destro"};
    static const char* const kState[] = {"tenuta bassa (premuto o in corto verso GND)", "libera", "tenuta alta"};
    for (int i = 0; i < 3; ++i) {
        printf("tasto %-8s GPIO %-2d linea %s\n", kName[i], board::buttonPin(i), kState[board::buttonLineState(i) + 1]);
    }
    int seconds = argc >= 2 ? atoi(argv[1]) : 10;
    if (seconds < 1) seconds = 1;
    if (seconds > 60) seconds = 60;
    printf("premi i tasti: guardo per %d secondi\n", seconds);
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
    for (int i = 0; i < 3; ++i) printf("tasto %-8s %d contatti\n", kName[i], presses[i]);
}

void cmdCard(int argc, char** argv) {
    const char* sub = argc >= 2 ? argv[1] : "";
    if (!strcmp(sub, "ls")) {
        cardList();
    } else if (!strcmp(sub, "log")) {
        cardPrintLog(argc >= 3 ? atoi(argv[2]) : 40);
    } else if (!strcmp(sub, "fetch") && argc >= 4) {
        printf("%s\n", cardFetch(argv[2], argv[3], argc >= 5 ? argv[4] : "") ? "ok" : "non riuscito");
    } else if (!strcmp(sub, "rm") && argc >= 3) {
        printf("%s\n", cardRemove(argv[2]) ? "ok" : "non c'era, o non si può togliere");
    } else if (!strcmp(sub, "free")) {
        uint32_t freeMb;
        if (board::sdFreeMb(freeMb)) printf("liberi %u MB\n", unsigned(freeMb));
        else printf("nessuna scheda montata\n");
    } else if (!strcmp(sub, "mount") || !strcmp(sub, "eject")) {
        cardRequest(sub[0] == 'm' ? CardRequest::Look : CardRequest::Eject, 5000);
        printCard();
    } else if (!strcmp(sub, "format")) {
        if (argc < 3 || strcmp(argv[2], "si") != 0) {
            printf("cancella tutto quello che c'è sulla scheda: per farlo davvero, 'sd format si'\n");
            return;
        }
        const uint32_t t0 = nowMs();
        const bool done = cardRequest(CardRequest::Format, 120000);  // a large card takes a while
        bool ok;
        {
            std::lock_guard<std::mutex> lock(state().mutex);
            ok = done && state().cardFormatted;
        }
        printf("%s in %u s\n", ok ? "formattata" : "formattazione non riuscita", unsigned((nowMs() - t0) / 1000));
        printCard();
    } else {
        printCard();
    }
}

void cmdSet(int argc, char** argv) {
    if (argc < 3) {
        printf("uso: set <brightness|dim|timeout|refresh|units|filter|volume|alerts|phone|place|language> <valore>\n");
        return;
    }
    State& st = state();
    std::lock_guard<std::mutex> lock(st.mutex);
    const int v = atoi(argv[2]);
    if (!strcmp(argv[1], "brightness")) st.settings.brightness = uint8_t(v);
    else if (!strcmp(argv[1], "dim")) st.settings.dimAfterSec = uint8_t(v);  // seconds without keys; 0 = never
    else if (!strcmp(argv[1], "timeout")) st.settings.screenTimeoutSec = uint16_t(v);
    else if (!strcmp(argv[1], "refresh")) st.settings.refreshSec = uint8_t(v);
    else if (!strcmp(argv[1], "units")) st.settings.units = pr::Units(v);
    else if (!strcmp(argv[1], "filter")) st.settings.filter = pr::Filter(v);
    else if (!strcmp(argv[1], "volume")) st.settings.volume = uint8_t(v);
    else if (!strcmp(argv[1], "phone")) st.settings.phoneAlways = v != 0;  // 1: Bluetooth always on
    else if (!strcmp(argv[1], "place")) st.settings.activePlace = uint8_t(v);  // index from 0; 255 = follow the phone
    else if (!strcmp(argv[1], "language")) st.settings.language = pr::Language(v);  // 0 English, 1 Italian
    else if (!strcmp(argv[1], "alerts")) {  // bits: 1 close, 2 emergency
        st.settings.alertOverhead = v & 1;
        st.settings.alertEmergency = v & 2;
    }
    else {
        printf("impostazione sconosciuta\n");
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
    } else if (!strcmp(cmd, "place") && argc >= 3) {
        std::lock_guard<std::mutex> lock(st.mutex);
        pr::Place& p = st.settings.places[0];
        p.pos = {atof(argv[1]), atof(argv[2])};
        snprintf(p.name, sizeof p.name, "%s", argc >= 4 ? argv[3] : "LUOGO");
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
        else if (net::adsbPretendDown(argv[1], !on)) {}                // an aircraft service that does not answer
        else printf("try fast|wifisleep|wifi|away|adsb.fi|adsb.lol on|off\n");
        printf("ok\n");
    } else if (!strcmp(cmd, "sound")) {
        const char* which = argc >= 2 ? argv[1] : "start";
        soundPlay(!strcmp(which, "overhead") ? Chime::Overhead : !strcmp(which, "emergency") ? Chime::Emergency
                  : !strcmp(which, "preview") ? Chime::Preview : Chime::Start);
        printf("%s\n", soundFitted() ? "ok (se il volume non è 0 e l'amplificatore è collegato, si sente)"
                                     : "questo firmware è stato compilato senza altoparlante");
    } else if (!strcmp(cmd, "update")) {
        char v[40];
        if (argc >= 2 && !strcmp(argv[1], "install")) {
            printf("%s\n", updateStart() ? "installazione avviata: alla fine il dispositivo si riavvia"
                                         : "niente da installare (serve pocket-radar/firmware.bin diverso da quello in uso)");
        } else {
            updatePrint();
            if (updateAvailable(v, sizeof v)) {
                printf("sulla scheda  %s, diverso da quello in uso: 'update install' lo installa\n", v);
            } else {
                printf("sulla scheda  nessun firmware da installare\n");
            }
        }
    } else if (!strcmp(cmd, "power")) {
        if (argc >= 3 && !strcmp(argv[1], "test")) {
            powerTest(atoi(argv[2]));
            printf("prova di sonno avviata: la porta USB tace finché dura, poi 'power' dà il risultato\n");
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
        printf("riavvio\n");
        fflush(stdout);
        vTaskDelay(pdMS_TO_TICKS(100));
        esp_restart();
    } else {
        printf("comando sconosciuto: scrivi help\n");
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
                else printf("troppe parole: al massimo %d (i tasti si scrivono anche attaccati: key rro)\n", kMaxArgs);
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
