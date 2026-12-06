// Backlight brightness by PWM. Does nothing when no pin is configured.
#include "board/board.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "sdkconfig.h"

namespace board {

namespace {
constexpr ledc_mode_t kMode = LEDC_LOW_SPEED_MODE;
constexpr ledc_channel_t kChannel = LEDC_CHANNEL_0;
constexpr uint32_t kMaxDuty = (1 << 10) - 1;
#ifdef CONFIG_PR_LCD_BL_ACTIVE_LOW
constexpr bool kActiveLow = true;
#else
constexpr bool kActiveLow = false;
#endif
bool s_ready = false;
}  // namespace

void backlightInit() {
    if (CONFIG_PR_LCD_PIN_BL < 0) return;
    const gpio_num_t pin = gpio_num_t(CONFIG_PR_LCD_PIN_BL);
    gpio_hold_dis(pin);  // it was held dark through the power-off sleep

    ledc_timer_config_t timer = {};
    timer.speed_mode = kMode;
    timer.timer_num = LEDC_TIMER_0;
    timer.duty_resolution = LEDC_TIMER_10_BIT;
    timer.freq_hz = 5000;
    // The internal RC oscillator: it does not change with the processor's
    // speed and keeps running in light sleep, so the light stays steady.
    timer.clk_cfg = LEDC_USE_RC_FAST_CLK;
    ESP_ERROR_CHECK(ledc_timer_config(&timer));

    ledc_channel_config_t ch = {};
    ch.gpio_num = pin;
    ch.speed_mode = kMode;
    ch.channel = kChannel;
    ch.timer_sel = LEDC_TIMER_0;
    ch.duty = 0;
    ch.flags.output_invert = kActiveLow;
    ch.sleep_mode = LEDC_SLEEP_MODE_KEEP_ALIVE;
    ESP_ERROR_CHECK(ledc_channel_config(&ch));
    s_ready = true;
}

void backlightSet(uint8_t percent) {
    if (!s_ready) return;
    if (percent > 100) percent = 100;
    // The eye is not linear: a squared curve makes 30% look like 30%.
    const uint32_t duty = kMaxDuty * percent * percent / 10000;
    ledc_set_duty(kMode, kChannel, duty);
    ledc_update_duty(kMode, kChannel);
}

void backlightOffForSleep() {
    if (!s_ready) return;
    // The PWM stops in deep sleep and the pin would float: park it at the
    // level that keeps the light off and hold it there.
    const gpio_num_t pin = gpio_num_t(CONFIG_PR_LCD_PIN_BL);
    ledc_stop(kMode, kChannel, 0);  // "off": the pin matrix inverts it for an active-low light
    gpio_hold_en(pin);
    s_ready = false;
}

}  // namespace board
