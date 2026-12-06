// Soft power-off: deep sleep until the OK key is pressed.
#include "board/board.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_sleep.h"
#include "freertos/task.h"
#include "sd_internal.h"
#include "sdkconfig.h"
#include "soc/soc_caps.h"

namespace board {

namespace {
esp_pm_lock_handle_t s_awake = nullptr;  // held while light sleep is not allowed
bool s_sleepAllowed = false;
}  // namespace

void powerSaveInit() {
    esp_pm_config_t pm = {};
    pm.max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ;
    pm.min_freq_mhz = 40;  // straight from the crystal: the PLL can stop
    pm.light_sleep_enable = true;
    ESP_ERROR_CHECK(esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "awake", &s_awake));
    esp_pm_lock_acquire(s_awake);
    ESP_ERROR_CHECK(esp_pm_configure(&pm));
}

void powerAllowSleep(bool allow) {
    if (!s_awake || allow == s_sleepAllowed) return;
    s_sleepAllowed = allow;
    if (allow) esp_pm_lock_release(s_awake);
    else esp_pm_lock_acquire(s_awake);
}

void powerOff() {
    ESP_LOGI("power", "going to sleep; press OK to wake up");
    backlightSet(0);
    displaySleep();
    backlightOffForSleep();
    // The panel stays deselected while we sleep: a floating CS would let noise in.
    gpio_hold_en(gpio_num_t(CONFIG_PR_LCD_PIN_CS));
    sdBeforeSleep();  // the same for the card

    const gpio_num_t ok = gpio_num_t(CONFIG_PR_BTN_PIN_OK);
    // Wait for the key to be released, or the device would wake up at once.
    while (gpio_get_level(ok) == 0) vTaskDelay(pdMS_TO_TICKS(20));
    vTaskDelay(pdMS_TO_TICKS(100));

    rtc_gpio_init(ok);
    rtc_gpio_set_direction(ok, RTC_GPIO_MODE_INPUT_ONLY);
    rtc_gpio_pullup_en(ok);
    rtc_gpio_pulldown_dis(ok);
    esp_sleep_enable_ext1_wakeup_io(1ULL << CONFIG_PR_BTN_PIN_OK, ESP_EXT1_WAKEUP_ANY_LOW);
#if !SOC_GPIO_SUPPORT_HOLD_SINGLE_IO_IN_DSLP
    gpio_deep_sleep_hold_en();  // keeps the backlight pin where backlightOffForSleep() left it
#endif
    esp_deep_sleep_start();
}

}  // namespace board
