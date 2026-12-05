// ST7735S driver: just enough to initialise the panel and push whole frames.
#include <cstring>

#include "board/board.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/task.h"
#include "sdkconfig.h"

namespace board {

namespace {

constexpr char TAG[] = "display";
constexpr int kW = 128, kH = 160;
// One SPI transfer carries at most 32 KB on this chip, so a frame goes out in bands.
constexpr int kBandRows = 80;
constexpr size_t kBandBytes = kW * kBandRows * 2;

// ST7735 commands
constexpr uint8_t SWRESET = 0x01, SLPIN = 0x10, SLPOUT = 0x11, NORON = 0x13, INVOFF = 0x20,
                  INVON = 0x21, DISPOFF = 0x28, DISPON = 0x29, CASET = 0x2A, RASET = 0x2B,
                  RAMWR = 0x2C, MADCTL = 0x36, COLMOD = 0x3A;

spi_device_handle_t s_spi = nullptr;
uint8_t* s_tx = nullptr;  // DMA-capable copy of one band, in panel byte order
LcdConfig s_cfg;

// The DC line tells the panel whether a transfer is a command (0) or data (1).
void IRAM_ATTR preTransfer(spi_transaction_t* t) {
    gpio_set_level(gpio_num_t(CONFIG_PR_LCD_PIN_DC), int(intptr_t(t->user)));
}

void send(bool data, const uint8_t* bytes, size_t n) {
    if (!n) return;
    spi_transaction_t t = {};
    t.length = n * 8;
    t.user = reinterpret_cast<void*>(intptr_t(data ? 1 : 0));
    if (n <= 4) {
        t.flags = SPI_TRANS_USE_TXDATA;
        std::memcpy(t.tx_data, bytes, n);
    } else {
        t.tx_buffer = bytes;
    }
    spi_device_polling_transmit(s_spi, &t);
}

void command(uint8_t cmd, const uint8_t* args = nullptr, size_t n = 0) {
    send(false, &cmd, 1);
    if (n) {
        // Copy to the stack: constant tables live in flash, which DMA cannot read.
        uint8_t buf[16];
        std::memcpy(buf, args, n);
        send(true, buf, n);
    }
}

template <size_t N>
void command(uint8_t cmd, const uint8_t (&args)[N]) {
    command(cmd, args, N);
}

// Sends the first `n` bytes of the band buffer as pixel data.
void sendPixels(size_t n) {
    spi_transaction_t t = {};
    t.length = n * 8;
    t.tx_buffer = s_tx;
    t.user = reinterpret_cast<void*>(intptr_t(1));
    spi_device_transmit(s_spi, &t);
}

void delayMs(int ms) {
    vTaskDelay(pdMS_TO_TICKS(ms));
}

void applyQuirks() {
    // MX | MY gives the usual portrait orientation of these modules.
    uint8_t madctl = s_cfg.flip ? 0x00 : 0xC0;
    if (s_cfg.bgr) madctl |= 0x08;
    command(MADCTL, &madctl, 1);
    command(s_cfg.invert ? INVON : INVOFF);
}

}  // namespace

LcdConfig lcdDefaults() {
    LcdConfig c;
#ifdef CONFIG_PR_LCD_BGR
    c.bgr = true;
#endif
#ifdef CONFIG_PR_LCD_INVERT
    c.invert = true;
#endif
#ifdef CONFIG_PR_LCD_FLIP
    c.flip = true;
#endif
    c.offsetX = CONFIG_PR_LCD_OFFSET_X;
    c.offsetY = CONFIG_PR_LCD_OFFSET_Y;
    return c;
}

void displayInit(const LcdConfig& cfg) {
    gpio_hold_dis(gpio_num_t(CONFIG_PR_LCD_PIN_CS));  // it was held high through the power-off sleep
    s_cfg = cfg;

    gpio_config_t io = {};
    io.mode = GPIO_MODE_OUTPUT;
    io.pin_bit_mask = 1ULL << CONFIG_PR_LCD_PIN_DC;
    if (CONFIG_PR_LCD_PIN_RST >= 0) io.pin_bit_mask |= 1ULL << CONFIG_PR_LCD_PIN_RST;
    gpio_config(&io);

    spi_bus_config_t bus = {};
    bus.sclk_io_num = CONFIG_PR_LCD_PIN_SCK;
    bus.mosi_io_num = CONFIG_PR_LCD_PIN_MOSI;
    bus.miso_io_num = -1;  // the SD card will add MISO on this same bus
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.max_transfer_sz = kBandBytes + 8;
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));

    spi_device_interface_config_t dev = {};
    dev.clock_speed_hz = CONFIG_PR_LCD_SPI_HZ;
    dev.mode = 0;
    dev.spics_io_num = CONFIG_PR_LCD_PIN_CS;
    dev.queue_size = 2;
    dev.pre_cb = preTransfer;
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &dev, &s_spi));

    s_tx = static_cast<uint8_t*>(heap_caps_malloc(kBandBytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    assert(s_tx);

    if (CONFIG_PR_LCD_PIN_RST >= 0) {
        gpio_set_level(gpio_num_t(CONFIG_PR_LCD_PIN_RST), 1);
        delayMs(5);
        gpio_set_level(gpio_num_t(CONFIG_PR_LCD_PIN_RST), 0);
        delayMs(20);
        gpio_set_level(gpio_num_t(CONFIG_PR_LCD_PIN_RST), 1);
        delayMs(120);
    }

    // Initialisation sequence for the ST7735S (frame rate, power, gamma).
    command(SWRESET);
    delayMs(150);
    command(SLPOUT);
    delayMs(200);
    static const uint8_t frmctr1[] = {0x01, 0x2C, 0x2D};
    static const uint8_t frmctr3[] = {0x01, 0x2C, 0x2D, 0x01, 0x2C, 0x2D};
    static const uint8_t invctr[] = {0x07};
    static const uint8_t pwctr1[] = {0xA2, 0x02, 0x84};
    static const uint8_t pwctr2[] = {0xC5};
    static const uint8_t pwctr3[] = {0x0A, 0x00};
    static const uint8_t pwctr4[] = {0x8A, 0x2A};
    static const uint8_t pwctr5[] = {0x8A, 0xEE};
    static const uint8_t vmctr1[] = {0x0E};
    static const uint8_t colmod[] = {0x05};  // 16 bits per pixel
    static const uint8_t gammaP[] = {0x02, 0x1C, 0x07, 0x12, 0x37, 0x32, 0x29, 0x2D,
                                     0x29, 0x25, 0x2B, 0x39, 0x00, 0x01, 0x03, 0x10};
    static const uint8_t gammaN[] = {0x03, 0x1D, 0x07, 0x06, 0x2E, 0x2C, 0x29, 0x2D,
                                     0x2E, 0x2E, 0x37, 0x3F, 0x00, 0x00, 0x02, 0x10};
    command(0xB1, frmctr1);
    command(0xB2, frmctr1);
    command(0xB3, frmctr3);
    command(0xB4, invctr);
    command(0xC0, pwctr1);
    command(0xC1, pwctr2);
    command(0xC2, pwctr3);
    command(0xC3, pwctr4);
    command(0xC4, pwctr5);
    command(0xC5, vmctr1);
    command(COLMOD, colmod);
    command(0xE0, gammaP);
    command(0xE1, gammaN);
    applyQuirks();
    command(NORON);
    delayMs(10);

    // Start from black instead of the random content of the panel memory
    // (which is 132x162, a little larger than the glass).
    std::memset(s_tx, 0, kBandBytes);
    for (int y = 0; y < 162; y += 54) {
        const uint8_t ca[] = {0, 0, 0, 131};
        const uint8_t ra[] = {0, uint8_t(y), 0, uint8_t(y + 53)};
        command(CASET, ca);
        command(RASET, ra);
        command(RAMWR);
        sendPixels(132 * 54 * 2);
    }
    command(DISPON);
    delayMs(50);
    ESP_LOGI(TAG, "ST7735 ready (bgr=%d invert=%d flip=%d offset=%d,%d, %d Hz)", s_cfg.bgr,
             s_cfg.invert, s_cfg.flip, s_cfg.offsetX, s_cfg.offsetY, CONFIG_PR_LCD_SPI_HZ);
}

void displayApply(const LcdConfig& cfg) {
    s_cfg = cfg;
    if (s_spi) applyQuirks();
}

void displayPush(const uint16_t* frame) {
    if (!s_spi) return;
    const uint8_t x0 = uint8_t(s_cfg.offsetX), y0 = uint8_t(s_cfg.offsetY);
    for (int row = 0; row < kH; row += kBandRows) {
        // The panel wants the high byte of each pixel first.
        const uint16_t* src = frame + row * kW;
        for (size_t i = 0; i < size_t(kW) * kBandRows; ++i) {
            const uint16_t p = src[i];
            s_tx[2 * i] = uint8_t(p >> 8);
            s_tx[2 * i + 1] = uint8_t(p);
        }
        const uint8_t ca[] = {0, x0, 0, uint8_t(x0 + kW - 1)};
        const uint8_t ra[] = {0, uint8_t(y0 + row), 0, uint8_t(y0 + row + kBandRows - 1)};
        command(CASET, ca);
        command(RASET, ra);
        command(RAMWR);
        sendPixels(kBandBytes);
    }
}

void displaySleep() {
    if (!s_spi) return;
    command(DISPOFF);
    command(SLPIN);
    delayMs(120);
}

void displayWake() {
    if (!s_spi) return;
    command(SLPOUT);
    delayMs(120);
    command(DISPON);
}

void displayTestPattern(uint16_t* frame) {
    auto rgb = [](int r, int g, int b) { return uint16_t(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); };
    const uint16_t bars[] = {rgb(255, 0, 0), rgb(0, 255, 0), rgb(0, 0, 255), rgb(255, 255, 255)};
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            uint16_t c;
            if (x == 0 || y == 0 || x == kW - 1 || y == kH - 1) c = rgb(255, 255, 255);  // frame
            else if (x < 3 || y < 3 || x >= kW - 3 || y >= kH - 3) c = 0;                 // black gap
            else if (y < 120) c = bars[(y - 3) * 4 / 117];                               // red, green, blue, white
            else c = rgb((x - 3) * 255 / (kW - 7), (x - 3) * 255 / (kW - 7), (x - 3) * 255 / (kW - 7));  // grey ramp
            frame[y * kW + x] = c;
        }
    }
    // A small arrow in the top-left corner shows the orientation.
    for (int i = 0; i < 12; ++i) {
        frame[(6 + i) * kW + 6] = 0;
        frame[6 * kW + 6 + i] = 0;
        frame[(6 + i) * kW + 6 + i] = 0;
    }
}

}  // namespace board
