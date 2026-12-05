// Wall clock: network time when available, otherwise whatever the phone says.
#include <cstdlib>
#include <ctime>
#include <sys/time.h>

#include "esp_sntp.h"
#include "net/net.h"

namespace net {

namespace {
volatile bool s_networkTime = false;  // set once the first answer from the time server arrived
void onNetworkTime(timeval*) { s_networkTime = true; }
}  // namespace

void clockSetTimezone(const char* posixTz) {
    setenv("TZ", posixTz, 1);
    tzset();
}

void clockInit(const char* posixTz) {
    clockSetTimezone(posixTz);
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    sntp_set_time_sync_notification_cb(onNetworkTime);
    esp_sntp_init();  // keeps retrying by itself until the network is up
}

bool clockValid() {
    return time(nullptr) > 1700000000;  // any date after 2023 means the clock was set
}

void clockSetUnix(uint32_t unixTime) {
    if (s_networkTime) return;  // network time is better than the phone's
    if (clockValid() && labs(long(time(nullptr)) - long(unixTime)) < 5) return;
    timeval tv = {};
    tv.tv_sec = time_t(unixTime);
    settimeofday(&tv, nullptr);
}

}  // namespace net
