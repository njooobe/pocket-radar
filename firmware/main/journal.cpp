// The latest warnings and errors, kept in memory. A device that runs away from
// the computer cannot be watched: when something went wrong an hour ago (the
// Wi-Fi dropped, a download failed) this is where the reason still is.
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "app.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "net/net.h"

namespace app {

namespace {

constexpr int kEntries = 32;
constexpr int kTextLen = 104;

struct Entry {
    time_t when;  // wall clock, 0 while it is not set
    char text[kTextLen];
};

Entry s_entries[kEntries];
int s_next = 0;   // where the next one goes
int s_count = 0;
SemaphoreHandle_t s_lock = nullptr;
vprintf_like_t s_output = nullptr;

// Every log line passes through here on its way to the USB port.
int onLog(const char* format, va_list args) {
    // Lines start with their level letter. Only warnings and errors are kept,
    // and only when the lock is free: logging must never wait for anything.
    if ((format[0] == 'W' || format[0] == 'E') && xSemaphoreTake(s_lock, 0) == pdTRUE) {
        Entry& e = s_entries[s_next];
        va_list copy;
        va_copy(copy, args);
        vsnprintf(e.text, sizeof e.text, format, copy);
        va_end(copy);
        e.text[strcspn(e.text, "\r\n")] = 0;
        e.when = net::clockValid() ? time(nullptr) : 0;
        s_next = (s_next + 1) % kEntries;
        if (s_count < kEntries) ++s_count;
        xSemaphoreGive(s_lock);
    }
    return s_output(format, args);
}

const char* resetReasonText(esp_reset_reason_t reason) {
    switch (reason) {
        case ESP_RST_PANIC: return "a crash";
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT: return "a watchdog (the firmware was stuck)";
        case ESP_RST_BROWNOUT: return "a drop of the supply voltage";
        default: return nullptr;  // power on, reset button, restart on request, wake from sleep
    }
}

}  // namespace

void journalInit() {
    s_lock = xSemaphoreCreateMutex();
    s_output = esp_log_set_vprintf(onLog);
    // The one thing worth knowing from before this start.
    if (const char* why = resetReasonText(esp_reset_reason())) {
        ESP_LOGW("app", "the previous run ended with %s", why);
    }
}

void journalPrint() {
    if (!s_lock || xSemaphoreTake(s_lock, pdMS_TO_TICKS(200)) != pdTRUE) return;
    if (s_count == 0) printf("nessun avviso da quando è acceso\n");
    for (int i = 0; i < s_count; ++i) {
        const Entry& e = s_entries[(s_next - s_count + i + kEntries) % kEntries];
        char stamp[12] = "--:--:--";
        if (e.when) {
            tm local;
            localtime_r(&e.when, &local);
            strftime(stamp, sizeof stamp, "%H:%M:%S", &local);
        }
        printf("%s  %s\n", stamp, e.text);
    }
    xSemaphoreGive(s_lock);
}

}  // namespace app
