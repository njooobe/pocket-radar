// How long a battery lasts is decided by how much of the time the chip spends
// in each of its states. This module lets it sleep when no computer listens
// on the USB port, keeps the count, and turns the count into an estimate.
//
// The estimate is arithmetic, not a measurement: the time spent in each state
// is measured here, the current of each state is the typical figure from the
// ESP32-S3 datasheet (v2.2, tables 5-7 to 5-10), and what the rest of the
// hardware draws (backlight, board) is assumed and said so.
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "app.h"
#include "board/board.h"
#include "driver/usb_serial_jtag.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net/net.h"

namespace app {

namespace {

constexpr char TAG[] = "power";

// Typical currents at 3.3 V, in mA.
constexpr float kSleepMa = 1.0f;     // light sleep 0.24 + PSRAM 0.14 + the crystal kept running for Bluetooth (assumed ~0.6)
constexpr float kIdle40Ma = 18.8f;   // awake and idle at 40 MHz, peripheral clocks on
constexpr float kIdle80Ma = 36.1f;   // awake at 80 MHz: a peripheral or the radio asked for the full bus clock
constexpr float kRun160Ma = 54.6f;   // one core working at 160 MHz
constexpr float kRadioRxMa = 88.0f;  // receiver on (Wi-Fi 88, Bluetooth 93)
constexpr float kRadioTxExtraMa = 200.0f;  // a transmission adds this much while it lasts
constexpr float kBtRfShare = 0.35f;  // assumed share of the Bluetooth controller's awake time with the radio on
constexpr float kTxShare = 0.04f;    // assumed share of the radio's awake time spent transmitting

struct Lock {
    char name[16];
    int64_t us;
    int64_t count;  // times taken
};

struct Snapshot {
    bool ok = false;
    int64_t atUs = 0;
    int64_t modeUs[4] = {};  // SLEEP, APB_MIN, APB_MAX, CPU_MAX
    Lock locks[24] = {};
    int lockCount = 0;
    int64_t sleeps = 0;      // times the chip went to sleep
    int64_t lockUs(const char* name) const {
        for (int i = 0; i < lockCount; ++i) {
            if (!strcmp(locks[i].name, name)) return locks[i].us;
        }
        return 0;
    }
    int64_t lockCountOf(const char* name) const {
        for (int i = 0; i < lockCount; ++i) {
            if (!strcmp(locks[i].name, name)) return locks[i].count;
        }
        return 0;
    }
};

// The SDK only prints its statistics: print them into memory and read them back.
Snapshot take() {
    Snapshot s;
    char* text = nullptr;
    size_t len = 0;
    FILE* f = open_memstream(&text, &len);
    if (!f) return s;
    esp_pm_dump_locks(f);
    fclose(f);
    s.atUs = esp_timer_get_time();
    static const char* const kModes[] = {"SLEEP", "APB_MIN", "APB_MAX", "CPU_MAX"};
    char* save = nullptr;
    for (char* line = strtok_r(text, "\n", &save); line; line = strtok_r(nullptr, "\n", &save)) {
        char a[24] = {}, b[24] = {};
        long long n1 = 0, n2 = 0, n3 = 0, n4 = 0;
        int mode = -1;
        sscanf(line, "%23s", a);
        for (int i = 0; i < 4; ++i) {
            if (!strcmp(a, kModes[i])) mode = i;
        }
        if (mode >= 0) {
            // "SLEEP     40 M        123456      12%": the time follows the M of the frequency.
            if (const char* m = strchr(line + strlen(a), 'M')) {
                s.modeUs[mode] = strtoll(m + 1, nullptr, 10);
                s.ok = true;
            }
        } else if (sscanf(line, "%23s %23s %lld %lld %lld %lld", a, b, &n1, &n2, &n3, &n4) == 6) {
            // A lock: name, type, argument, held now, times taken, time held.
            if (s.lockCount < int(sizeof s.locks / sizeof s.locks[0])) {
                Lock& l = s.locks[s.lockCount++];
                snprintf(l.name, sizeof l.name, "%s", a);
                l.us = n4;
                l.count = n3;
            }
        } else if (sscanf(line, "light_sleep_counts:%lld", &n1) == 1) {
            s.sleeps = n1;
        }
    }
    free(text);
    return s;
}

// How long each task has run, to see who keeps the processor awake.
struct TaskUse {
    char name[12];
    uint32_t us;
    int8_t core;  // -1: free to run on either
};
constexpr int kMaxTasks = 40;
struct TaskSnapshot {
    TaskUse tasks[kMaxTasks];
    int count = 0;
    uint32_t totalUs = 0;
};

void takeTasks(TaskSnapshot& out) {
    static TaskStatus_t status[kMaxTasks];  // only the monitor task and the console use this, never together in a test
    uint32_t total = 0;
    const UBaseType_t n = uxTaskGetSystemState(status, kMaxTasks, &total);
    out.count = int(n);
    out.totalUs = total;
    for (UBaseType_t i = 0; i < n; ++i) {
        snprintf(out.tasks[i].name, sizeof out.tasks[i].name, "%s", status[i].pcTaskName);
        out.tasks[i].us = uint32_t(status[i].ulRunTimeCounter);
        out.tasks[i].core = status[i].xCoreID == tskNO_AFFINITY ? int8_t(-1) : int8_t(status[i].xCoreID);
    }
}

void describeTasks(const TaskSnapshot& a, const TaskSnapshot& b) {
    const uint32_t total = b.totalUs - a.totalUs;
    if (b.count == 0 || total == 0) return;
    printf("chi lavora    (quota del tempo di un nucleo; chi dorme sta sotto IDLE)\n");
    for (int i = 0; i < b.count; ++i) {
        uint32_t before = 0;
        for (int k = 0; k < a.count; ++k) {
            if (!strcmp(a.tasks[k].name, b.tasks[i].name) && a.tasks[k].core == b.tasks[i].core) before = a.tasks[k].us;
        }
        const float share = 100.0f * float(b.tasks[i].us - before) / float(total);
        if (share < 0.15f) continue;
        printf("  %-11s %5.1f%%  %s\n", b.tasks[i].name, share,
               b.tasks[i].core < 0 ? "nucleo qualsiasi" : b.tasks[i].core == 0 ? "nucleo 0" : "nucleo 1");
    }
}

struct Test {
    bool running = false, done = false;
    int seconds = 0;
    Snapshot before, after;
    TaskSnapshot tasksBefore, tasksAfter;
    uint8_t brightness = 0;
    bool wifi = false, phone = false, displayOn = false;
};
Test s_test;
volatile int s_testRequest = 0;  // seconds asked from the console
volatile bool s_usb = true;

void describe(const Snapshot& from, const Snapshot& to, uint8_t brightness, bool displayOn) {
    const double total = double(to.atUs - from.atUs);
    if (total <= 0) return;
    double share[4];
    double known = 0;
    for (int i = 0; i < 4; ++i) {
        share[i] = double(to.modeUs[i] - from.modeUs[i]) / total;
        known += share[i];
    }
    // Each radio holds a lock of its own for as long as it is awake.
    const double wifi = double(to.lockUs("wifi") - from.lockUs("wifi")) / total;
    const double bt = double(to.lockUs("bt") - from.lockUs("bt")) / total;
    const double spi = double(to.lockUs("spi_master") - from.lockUs("spi_master")) / total;
    const double busy0 = double(to.lockUs("rtos0") - from.lockUs("rtos0")) / total;
    const double busy1 = double(to.lockUs("rtos1") - from.lockUs("rtos1")) / total;
    printf("intervallo    %.0f s\n", total / 1e6);
    printf("processore    dorme %.1f%%, sveglio a 40 MHz %.1f%%, a 80 MHz %.1f%%, al lavoro a 160 MHz %.1f%%\n", share[0] * 100,
           share[1] * 100, share[2] * 100, share[3] * 100);
    printf("al lavoro     nucleo 0 (rete) %.1f%%, nucleo 1 (schermo) %.1f%%, display in trasmissione %.1f%%\n", busy0 * 100,
           busy1 * 100, spi * 100);
    printf("radio sveglia Wi-Fi %.1f%%, Bluetooth %.1f%% del tempo\n", wifi * 100, bt * 100);
    // Every time the chip wakes it stays up for a while whatever the reason: how often counts.
    const double seconds = total / 1e6;
    const double sleeps = double(to.sleeps - from.sleeps) / seconds;
    const double wifiWakes = double(to.lockCountOf("wifi") - from.lockCountOf("wifi")) / seconds;
    const double btWakes = double(to.lockCountOf("bt") - from.lockCountOf("bt")) / seconds;
    if (sleeps > 0) {
        printf("risvegli      %.1f al secondo, %.1f ms svegli ogni volta (Wi-Fi %.1f/s per %.1f ms, Bluetooth %.1f/s per %.1f ms)\n",
               sleeps, (1 - share[0]) * 1000 / sleeps, wifiWakes, wifiWakes > 0 ? wifi * 1000 / wifiWakes : 0, btWakes,
               btWakes > 0 ? bt * 1000 / btWakes : 0);
    }

    // The Wi-Fi receiver is on for as long as its modem is awake; the Bluetooth
    // controller is awake for some milliseconds around each connection event
    // and listens for a part of them (kBtRfShare, assumed).
    double radio = wifi + bt * kBtRfShare;
    if (radio > 1) radio = 1;
    const double chip = share[0] * kSleepMa + share[1] * kIdle40Ma + share[2] * kIdle80Ma + share[3] * kRun160Ma;
    // While the receiver is on the chip draws the receive figure instead of the idle one.
    const double radioMa = radio * (kRadioRxMa - kIdle80Ma) + radio * kTxShare * kRadioTxExtraMa;
    printf("stima chip    %.1f mA (processore %.1f + radio %.1f)\n", chip + radioMa, chip, radioMa);
    const double duty = displayOn ? double(brightness) * brightness / 10000.0 : 0;
    printf("              più retroilluminazione (%d%% = %.0f%% del tempo accesa) e il resto della scheda: vedi docs/consumi.md\n",
           displayOn ? brightness : 0, duty * 100);
}

void monitorTask(void*) {
    int quiet = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        // A computer on the USB port keeps the chip awake: sleeping stops the port.
        const bool usb = usb_serial_jtag_is_connected();
        quiet = usb ? 0 : quiet + 1;
        s_usb = usb;

        if (s_testRequest && !s_test.running) {
            // (Not "s_test = Test()": the copy would pass through this task's stack, and it is large.)
            s_test.done = false;
            s_test.seconds = s_testRequest;
            s_testRequest = 0;
            s_test.running = true;
            {
                std::lock_guard<std::mutex> lock(state().mutex);
                s_test.brightness = state().settings.brightness;
                s_test.displayOn = state().ui->displayOn();
            }
            s_test.wifi = net::wifiState().connected;
            s_test.phone = blePhoneReady();
            ESP_LOGW(TAG, "sleep test for %d s: the USB port goes quiet", s_test.seconds);
            vTaskDelay(pdMS_TO_TICKS(300));  // let the line above out
            s_test.before = take();
            takeTasks(s_test.tasksBefore);
            board::powerAllowSleep(true);
            vTaskDelay(pdMS_TO_TICKS(s_test.seconds * 1000));
            s_test.after = take();
            takeTasks(s_test.tasksAfter);
            board::powerAllowSleep(false);
            s_test.running = false;
            s_test.done = true;
            ESP_LOGW(TAG, "sleep test over");
            quiet = 0;
            continue;
        }
        // Two seconds without a computer: nobody is listening, sleep is allowed.
        board::powerAllowSleep(quiet >= 2);
    }
}

}  // namespace

void powerInit() {
    board::powerSaveInit();
    xTaskCreate(monitorTask, "power", 6144, nullptr, 2, nullptr);
}

void powerHoldFast(bool hold) {
    static esp_pm_lock_handle_t lock = nullptr;
    static bool held = false;
    if (!lock) esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "fast", &lock);
    if (!lock || hold == held) return;
    held = hold;
    if (hold) esp_pm_lock_acquire(lock);
    else esp_pm_lock_release(lock);
}

void powerTest(int seconds) {
    if (seconds < 5) seconds = 5;
    if (seconds > 600) seconds = 600;
    s_testRequest = seconds;
}

void powerTasks(int seconds) {
    static TaskSnapshot a, b;
    takeTasks(a);
    vTaskDelay(pdMS_TO_TICKS((seconds < 1 ? 1 : seconds > 60 ? 60 : seconds) * 1000));
    takeTasks(b);
    describeTasks(a, b);
}

void powerPrint(bool raw) {
    if (raw) {
        esp_pm_dump_locks(stdout);
        return;
    }
    printf("USB           %s\n", s_usb ? "un computer ascolta: niente sonno (solo rallentamento)" : "nessuno ascolta: sonno permesso");
    static Snapshot last;  // between two calls of this command
    const Snapshot now = take();
    if (!now.ok) {
        printf("statistiche non disponibili\n");
        return;
    }
    uint8_t brightness;
    bool displayOn;
    {
        std::lock_guard<std::mutex> lock(state().mutex);
        brightness = state().settings.brightness;
        displayOn = state().ui->displayOn();
    }
    printf("--- dall'ultima volta che l'hai chiesto (o dall'accensione)\n");
    describe(last, now, brightness, displayOn);
    last = now;
    if (s_test.running) {
        printf("--- prova di sonno in corso\n");
    } else if (s_test.done) {
        printf("--- ultima prova di sonno (Wi-Fi %s, telefono %s, display %s)\n", s_test.wifi ? "collegato" : "no",
               s_test.phone ? "collegato" : "no", s_test.displayOn ? "acceso" : "spento");
        describe(s_test.before, s_test.after, s_test.brightness, s_test.displayOn);
        describeTasks(s_test.tasksBefore, s_test.tasksAfter);
    }
}

}  // namespace app
