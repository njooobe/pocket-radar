// Wall clock: network time when available, otherwise whatever the phone says.
#include <cstdlib>
#include <ctime>
#include <sys/time.h>

#include "esp_sntp.h"
#include "net/net.h"

namespace net {

void clockSetTimezone(const char* posixTz) {
    setenv("TZ", posixTz, 1);
    tzset();
}

void clockInit(const char* posixTz) {
    clockSetTimezone(posixTz);
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_init();  // keeps retrying by itself until the network is up
}

bool clockValid() {
    return time(nullptr) > 1700000000;  // any date after 2023 means the clock was set
}

void clockSetUnix(uint32_t unixTime) {
    if (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) return;
    if (clockValid() && labs(long(time(nullptr)) - long(unixTime)) < 5) return;
    timeval tv = {};
    tv.tv_sec = time_t(unixTime);
    settimeofday(&tv, nullptr);
}

}  // namespace net
