// Sound through a digital amplifier (MAX98357A or similar): three I2S wires,
// plus one that switches the amplifier off between sounds.
#include "board/board.h"
#include "sdkconfig.h"

#if CONFIG_PR_SPK_ENABLE

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace board {

namespace {
constexpr char TAG[] = "speaker";
i2s_chan_handle_t s_tx = nullptr;
bool s_running = false;

void amplifier(bool on) {
#if CONFIG_PR_SPK_PIN_SD >= 0
    gpio_set_level(gpio_num_t(CONFIG_PR_SPK_PIN_SD), on ? 1 : 0);
#else
    (void)on;
#endif
}

bool create() {
    if (s_tx) return true;
#if CONFIG_PR_SPK_PIN_SD >= 0
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << CONFIG_PR_SPK_PIN_SD;
    io.mode = GPIO_MODE_OUTPUT;
    gpio_config(&io);
    amplifier(false);
#endif
    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan.dma_desc_num = 4;
    chan.dma_frame_num = 256;
    chan.auto_clear = true;  // silence, not a repeated buffer, when nothing is written
    if (i2s_new_channel(&chan, &s_tx, nullptr) != ESP_OK) {
        s_tx = nullptr;
        return false;
    }
    i2s_std_config_t std = {};
    std.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(kSpeakerRate);
    std.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO);
    std.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;  // the same sample left and right, whichever the amplifier listens to
    std.gpio_cfg.mclk = I2S_GPIO_UNUSED;
    std.gpio_cfg.bclk = gpio_num_t(CONFIG_PR_SPK_PIN_BCLK);
    std.gpio_cfg.ws = gpio_num_t(CONFIG_PR_SPK_PIN_LRC);
    std.gpio_cfg.dout = gpio_num_t(CONFIG_PR_SPK_PIN_DIN);
    std.gpio_cfg.din = I2S_GPIO_UNUSED;
    if (i2s_channel_init_std_mode(s_tx, &std) != ESP_OK) {
        ESP_LOGW(TAG, "the I2S output did not start");
        i2s_del_channel(s_tx);
        s_tx = nullptr;
        return false;
    }
    return true;
}
}  // namespace

bool speakerFitted() {
    return true;
}

bool speakerStart() {
    if (s_running) return true;
    if (!create() || i2s_channel_enable(s_tx) != ESP_OK) return false;
    amplifier(true);
    // The amplifier needs a few milliseconds of clock before it plays.
    vTaskDelay(pdMS_TO_TICKS(12));
    s_running = true;
    return true;
}

void speakerWrite(const int16_t* samples, size_t count) {
    if (!s_running) return;
    size_t written = 0;
    i2s_channel_write(s_tx, samples, count * sizeof(int16_t), &written, pdMS_TO_TICKS(500));
}

void speakerStop() {
    if (!s_running) return;
    s_running = false;
    // Let what is queued come out (four buffers of 16 ms) before the clock stops.
    vTaskDelay(pdMS_TO_TICKS(80));
    amplifier(false);
    i2s_channel_disable(s_tx);
}

}  // namespace board

#else  // no speaker in this build

namespace board {
bool speakerFitted() { return false; }
bool speakerStart() { return false; }
void speakerWrite(const int16_t*, size_t) {}
void speakerStop() {}
}  // namespace board

#endif
