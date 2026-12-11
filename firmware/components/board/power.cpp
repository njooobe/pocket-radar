// Power: saving it while running, and the switch on the OK key.
//
// On the battery the 3.3 V regulator runs only while its enable line is up:
// the OK key raises it, and from then on the hold pin does (the circuit is in
// hardware/wiring.md). Letting the pin go is switching off. The bootloader
// raises it first (bootloader_components/power_hold); here it is kept.
//
// With USB plugged into the board, letting go switches nothing off: the
// board's own regulator feeds the chip. The device then sleeps instead, as it
// does without the circuit, with the pin high again (the regulator, disabled
// while something else feeds its output, would waste 55 mA there) and wakes
// every ten minutes to see whether USB is still feeding it.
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

constexpr bool kHasHold = CONFIG_PR_PWR_PIN_HOLD >= 0;
constexpr gpio_num_t kHold = gpio_num_t(CONFIG_PR_PWR_PIN_HOLD);
constexpr uint64_t kHoldMask = kHasHold ? 1ULL << CONFIG_PR_PWR_PIN_HOLD : 0;
constexpr gpio_num_t kOk = gpio_num_t(CONFIG_PR_BTN_PIN_OK);
// Once the regulator is disabled it empties the 3.3 V line through 60 ohm:
// after this long, a chip that still runs is fed by something else.
constexpr uint32_t kFallMs = 300;
constexpr uint64_t kLookAgainUs = 10ULL * 60 * 1000 * 1000;

// The pin high and held there: it stays so through a restart and any sleep.
void holdOn() {
    if (!kHasHold) return;
    gpio_set_level(kHold, 1);  // the level first: the pin never drives low
    gpio_config_t io = {};
    io.pin_bit_mask = kHoldMask;
    io.mode = GPIO_MODE_OUTPUT;
    gpio_config(&io);
    gpio_sleep_sel_dis(kHold);  // light sleep disables the pins that do not ask to be left alone
    gpio_hold_en(kHold);
}

// On the battery this is the end, unless the OK key is down: it keeps the
// regulator on by itself until it is let go.
void holdLetGo() {
    if (!kHasHold) return;
    gpio_set_level(kHold, 0);
    gpio_hold_dis(kHold);
}

// Deep sleep until the OK key is pressed. The pins held before it stay held.
[[noreturn]] void sleepUntilKey() {
    rtc_gpio_init(kOk);
    rtc_gpio_set_direction(kOk, RTC_GPIO_MODE_INPUT_ONLY);
    rtc_gpio_pullup_en(kOk);
    rtc_gpio_pulldown_dis(kOk);
    esp_sleep_enable_ext1_wakeup_io(1ULL << kOk, ESP_EXT1_WAKEUP_ANY_LOW);
    if (kHasHold) esp_sleep_enable_timer_wakeup(kLookAgainUs);
#if !SOC_GPIO_SUPPORT_HOLD_SINGLE_IO_IN_DSLP
    gpio_deep_sleep_hold_en();  // keeps the backlight pin where backlightOffForSleep() left it
#endif
    esp_deep_sleep_start();
}

}  // namespace

void powerStart() {
    if (!kHasHold) return;
    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) {
        // Switched off while USB fed the board, and woken to look again. If
        // USB has gone since, the battery has been feeding a sleeping chip:
        // letting go ends that. The display and its light are still held dark.
        holdLetGo();
        vTaskDelay(pdMS_TO_TICKS(kFallMs));
        holdOn();
        ESP_LOGI("power", "switched off, and USB still feeds the board: asleep again");
        sleepUntilKey();
    }
    holdOn();
}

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
    ESP_LOGI("power", "switching off; press OK to switch on again");
    backlightSet(0);
    displaySleep();
    backlightOffForSleep();
    // The panel stays deselected while we sleep: a floating CS would let noise in.
    gpio_hold_en(gpio_num_t(CONFIG_PR_LCD_PIN_CS));
    sdBeforeSleep();  // the same for the card

    // Everything is put away: on the battery the power goes here, or when the
    // key that asked for it is let go.
    holdLetGo();
    // Wait for the key to be released, or the device would wake up at once.
    while (gpio_get_level(kOk) == 0) vTaskDelay(pdMS_TO_TICKS(20));
    vTaskDelay(pdMS_TO_TICKS(100));
    if (kHasHold) {
        vTaskDelay(pdMS_TO_TICKS(kFallMs));
        holdOn();  // still running: USB feeds the board, or there is no switch circuit
    }
    sleepUntilKey();
}

}  // namespace board
