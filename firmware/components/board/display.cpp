// ST7735S driver: just enough to initialise the panel and push whole frames.
#include <algorithm>
#include <cstring>

#include "board/board.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/task.h"
#include "sd_internal.h"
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
uint16_t* s_shown = nullptr;   // what the panel holds, as far as we know
bool s_shownValid = false;     // false after anything that may have changed it behind displayPush()
LcdConfig s_cfg;
LcdProbe s_probe;
LcdPeek s_peek;

void delayMs(int ms) {
    vTaskDelay(pdMS_TO_TICKS(ms));
}

// ---- Asking the panel, one bit at a time -------------------------------------
// The controller answers on the same line it listens on (SDA). The SPI driver
// has no use for that, so the questions are asked by hand on plain pins, slowly,
// before the driver takes them.
constexpr gpio_num_t kCs = gpio_num_t(CONFIG_PR_LCD_PIN_CS), kDc = gpio_num_t(CONFIG_PR_LCD_PIN_DC),
                     kSck = gpio_num_t(CONFIG_PR_LCD_PIN_SCK), kSda = gpio_num_t(CONFIG_PR_LCD_PIN_MOSI);
constexpr uint32_t kHalfBitUs = 25;  // long enough for a weak pull to settle an unconnected wire

void slowWrite(uint8_t byte) {
    gpio_set_direction(kSda, GPIO_MODE_OUTPUT);
    for (int bit = 7; bit >= 0; --bit) {
        gpio_set_level(kSda, (byte >> bit) & 1);
        esp_rom_delay_us(kHalfBitUs);
        gpio_set_level(kSck, 1);  // the panel reads on the rising edge
        esp_rom_delay_us(kHalfBitUs);
        if (bit == 0) gpio_set_direction(kSda, GPIO_MODE_INPUT);  // let go before it may answer
        gpio_set_level(kSck, 0);
    }
}

void slowSend(uint8_t byte, bool data) {
    gpio_set_level(kDc, data ? 1 : 0);
    gpio_set_level(kCs, 0);
    slowWrite(byte);
    gpio_set_level(kCs, 1);
    gpio_set_direction(kSda, GPIO_MODE_OUTPUT);
}

void slowCommand(uint8_t cmd) {
    slowSend(cmd, false);
}

// The pins as plain outputs, the panel deselected.
void plainPins() {
    gpio_config_t io = {};
    io.mode = GPIO_MODE_OUTPUT;
    io.pin_bit_mask = (1ULL << kDc) | (1ULL << kCs) | (1ULL << kSck);
    if (CONFIG_PR_LCD_PIN_RST >= 0) io.pin_bit_mask |= 1ULL << CONFIG_PR_LCD_PIN_RST;
    gpio_set_level(kCs, 1);
    gpio_config(&io);
    io.mode = GPIO_MODE_INPUT_OUTPUT;  // SDA is also read back
    io.pin_bit_mask = 1ULL << kSda;
    gpio_config(&io);
    gpio_set_level(kCs, 1);
    gpio_set_level(kSck, 0);
}

constexpr uint8_t RDDID = 0x04, RDDPM = 0x0A, RDDMADCTL = 0x0B, RDDCOLMOD = 0x0C;

// Sends a read command and returns the `bits` that come back. The longer
// answers are preceded by one empty clock.
uint32_t slowRead(uint8_t cmd, int bits, gpio_pull_mode_t pull) {
    gpio_set_pull_mode(kSda, pull);
    gpio_set_level(kDc, 0);
    gpio_set_level(kCs, 0);
    slowWrite(cmd);
    if (bits > 8) {
        esp_rom_delay_us(kHalfBitUs);
        gpio_set_level(kSck, 1);
        esp_rom_delay_us(kHalfBitUs);
        gpio_set_level(kSck, 0);
    }
    uint32_t value = 0;
    for (int i = 0; i < bits; ++i) {
        esp_rom_delay_us(kHalfBitUs);
        value = (value << 1) | uint32_t(gpio_get_level(kSda));
        gpio_set_level(kSck, 1);
        esp_rom_delay_us(kHalfBitUs);
        gpio_set_level(kSck, 0);
    }
    gpio_set_level(kCs, 1);
    gpio_set_pull_mode(kSda, GPIO_FLOATING);
    gpio_set_direction(kSda, GPIO_MODE_OUTPUT);
    return value;
}

// Reads `n` bytes after a command, exactly as they come.
void slowReadBytes(uint8_t cmd, uint8_t* out, int n) {
    gpio_set_pull_mode(kSda, GPIO_PULLDOWN_ONLY);
    gpio_set_level(kDc, 0);
    gpio_set_level(kCs, 0);
    slowWrite(cmd);
    gpio_set_level(kDc, 1);
    for (int i = 0; i < n; ++i) {
        uint8_t value = 0;
        for (int bit = 0; bit < 8; ++bit) {
            esp_rom_delay_us(kHalfBitUs);
            value = uint8_t((value << 1) | gpio_get_level(kSda));
            gpio_set_level(kSck, 1);
            esp_rom_delay_us(kHalfBitUs);
            gpio_set_level(kSck, 0);
        }
        out[i] = value;
    }
    gpio_set_level(kCs, 1);
    gpio_set_pull_mode(kSda, GPIO_FLOATING);
    gpio_set_direction(kSda, GPIO_MODE_OUTPUT);
}

// Resets the panel and finds out whether its controller is there.
void resetAndProbe() {
    plainPins();
    sdEarly();  // the card first: after this the panel's traffic means nothing to it

    if (CONFIG_PR_LCD_PIN_RST >= 0) {
        gpio_set_level(gpio_num_t(CONFIG_PR_LCD_PIN_RST), 1);
        delayMs(5);
        gpio_set_level(gpio_num_t(CONFIG_PR_LCD_PIN_RST), 0);
        delayMs(20);
        gpio_set_level(gpio_num_t(CONFIG_PR_LCD_PIN_RST), 1);
        delayMs(150);
    }

    LcdProbe p;
    // A wire that nobody drives follows the pull; a controller does not care.
    p.idleHigh = uint8_t(slowRead(RDDPM, 8, GPIO_PULLUP_ONLY));
    p.idleLow = uint8_t(slowRead(RDDPM, 8, GPIO_PULLDOWN_ONLY));
    p.powerBefore = p.idleLow;
    // An unpowered panel holds the line at 0 through its protection diodes,
    // so all zeros (or all ones) is not an answer either.
    p.answers = p.idleHigh == p.idleLow && p.idleLow != 0x00 && p.idleLow != 0xFF;
    const uint32_t id = slowRead(RDDID, 24, GPIO_PULLDOWN_ONLY);
    p.id[0] = uint8_t(id >> 16);
    p.id[1] = uint8_t(id >> 8);
    p.id[2] = uint8_t(id);

    // Does it also hear us? Waking it up sets a bit in the byte read before.
    slowCommand(SLPOUT);
    delayMs(130);
    p.powerAfter = uint8_t(slowRead(RDDPM, 8, GPIO_PULLDOWN_ONLY));
    p.obeys = p.answers && (p.powerAfter & 0x10) && !(p.powerBefore & 0x10) &&
              p.powerAfter == uint8_t(slowRead(RDDPM, 8, GPIO_PULLUP_ONLY));

    // And the A0 line? A parameter is taken as one only while A0 is high: write
    // an unusual orientation byte and read it back. (With A0 stuck low the
    // panel would take every parameter and every pixel for a command.)
    slowCommand(MADCTL);
    slowSend(0x48, true);
    p.dataEcho = uint8_t(slowRead(RDDMADCTL, 8, GPIO_PULLDOWN_ONLY));
    p.dataLine = p.obeys && p.dataEcho == 0x48;
    s_probe = p;

    if (p.obeys && !p.dataLine) {
        ESP_LOGW(TAG, "panel answers, but parameters do not get through (read %02X, not 48): check the A0 wire",
                 p.dataEcho);
    } else if (p.obeys) {
        ESP_LOGI(TAG, "panel answers: id %02X %02X %02X, power mode %02X -> %02X", p.id[0], p.id[1], p.id[2],
                 p.powerBefore, p.powerAfter);
    } else if (p.answers) {
        ESP_LOGW(TAG, "panel answers (%02X) but did not wake up (%02X): check CS, A0 and RESET", p.powerBefore,
                 p.powerAfter);
    } else {
        ESP_LOGW(TAG, "panel does not answer (read %02X pulled up, %02X pulled down): check VCC, GND, CS, SCK, SDA",
                 p.idleHigh, p.idleLow);
    }
}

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

void command(uint8_t cmd) {
    send(false, &cmd, 1);
}

void commandWith(uint8_t cmd, const uint8_t* args, size_t n) {
    send(false, &cmd, 1);
    // Copy to the stack: constant tables live in flash, which DMA cannot read.
    uint8_t buf[16];
    std::memcpy(buf, args, n);
    send(true, buf, n);
}

// A command with its parameters. This must stay the only two-argument
// `command`: next to one taking a pointer with a defaulted length, C++ picks
// the pointer for an array argument and the parameters are silently dropped
// (it happened: the panel stayed white).
template <size_t N>
void command(uint8_t cmd, const uint8_t (&args)[N]) {
    static_assert(N <= 16, "too many parameters for the copy on the stack");
    commandWith(cmd, args, N);
}

// Sends the first `n` bytes of the band buffer as pixel data.
void sendPixels(size_t n) {
    spi_transaction_t t = {};
    t.length = n * 8;
    t.tx_buffer = s_tx;
    t.user = reinterpret_cast<void*>(intptr_t(1));
    spi_device_transmit(s_spi, &t);
}


void applyQuirks() {
    // MX | MY gives the usual portrait orientation of these modules.
    uint8_t madctl = s_cfg.flip ? 0x00 : 0xC0;
    if (s_cfg.bgr) madctl |= 0x08;
    commandWith(MADCTL, &madctl, 1);
    command(s_cfg.invert ? INVON : INVOFF);
}

void busUp() {
    s_shownValid = false;  // the bus was taken away: the panel was reset, or talked to by hand
    spi_bus_config_t bus = {};
    bus.sclk_io_num = CONFIG_PR_LCD_PIN_SCK;
    bus.mosi_io_num = CONFIG_PR_LCD_PIN_MOSI;
#ifdef CONFIG_PR_SD_ENABLE
    // A card on these wires answers here; the panel never does.
    bus.miso_io_num = kSdOwnWires ? -1 : CONFIG_PR_SD_PIN_MISO;
#else
    bus.miso_io_num = -1;
#endif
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
    sdBusUp();
}

void busDown() {
    if (!s_spi) return;
    sdBusDown();  // the card leaves the bus first, or the bus cannot be freed
    spi_bus_remove_device(s_spi);
    s_spi = nullptr;
    spi_bus_free(SPI2_HOST);
}

// Did the initialisation sent by the SPI driver arrive? Takes the pins back
// for a moment and asks the panel what it holds now.
void verifyInit() {
    busDown();
    plainPins();
    LcdProbe& p = s_probe;
    p.spiPower = uint8_t(slowRead(RDDPM, 8, GPIO_PULLDOWN_ONLY));
    p.spiMadctl = uint8_t(slowRead(RDDMADCTL, 8, GPIO_PULLDOWN_ONLY));
    p.spiColmod = uint8_t(slowRead(RDDCOLMOD, 8, GPIO_PULLDOWN_ONLY));
    const uint8_t madctl = uint8_t((s_cfg.flip ? 0x00 : 0xC0) | (s_cfg.bgr ? 0x08 : 0x00));
    p.spiOk = p.answers && (p.spiPower & 0x14) == 0x14 && p.spiMadctl == madctl && (p.spiColmod & 0x07) == 0x05;
    if (p.answers && !p.spiOk) {
        ESP_LOGW(TAG, "the initialisation did not arrive: power mode %02X (9C), orientation %02X (%02X), format %02X (05)",
                 p.spiPower, p.spiMadctl, madctl, p.spiColmod);
    }
    busUp();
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
    gpio_hold_dis(kCs);  // it was held high through the power-off sleep
    s_cfg = cfg;
    if (!s_tx) s_tx = static_cast<uint8_t*>(heap_caps_malloc(kBandBytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    assert(s_tx);

    resetAndProbe();  // on plain pins, before the SPI driver takes them
    busUp();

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
    verifyInit();
    ESP_LOGI(TAG, "ST7735 ready (bgr=%d invert=%d flip=%d offset=%d,%d, %d Hz)", s_cfg.bgr,
             s_cfg.invert, s_cfg.flip, s_cfg.offsetX, s_cfg.offsetY, CONFIG_PR_LCD_SPI_HZ);
}

void displayReinit() {
    busDown();
    displayInit(s_cfg);
}

const LcdProbe& displayProbe() {
    return s_probe;
}

void displayPeek(const uint16_t* frame) {
    if (!s_spi) return;
    busDown();
    plainPins();
    LcdPeek k;
    k.power = uint8_t(slowRead(RDDPM, 8, GPIO_PULLDOWN_ONLY));
    k.madctl = uint8_t(slowRead(RDDMADCTL, 8, GPIO_PULLDOWN_ONLY));
    k.colmod = uint8_t(slowRead(RDDCOLMOD, 8, GPIO_PULLDOWN_ONLY));
    // One pixel from each band of the test image, and one from the grey ramp.
    static const uint8_t kAt[LcdPeek::kPixels][2] = {{64, 20}, {64, 50}, {64, 80}, {64, 110}, {100, 140}};
    constexpr uint8_t RAMRD = 0x2E;
    for (int i = 0; i < LcdPeek::kPixels; ++i) {
        k.x[i] = kAt[i][0];
        k.y[i] = kAt[i][1];
        k.sent[i] = frame[k.y[i] * kW + k.x[i]];
        const uint8_t px = uint8_t(k.x[i] + s_cfg.offsetX), py = uint8_t(k.y[i] + s_cfg.offsetY);
        slowCommand(CASET);
        slowSend(0, true); slowSend(px, true); slowSend(0, true); slowSend(px, true);
        slowCommand(RASET);
        slowSend(0, true); slowSend(py, true); slowSend(0, true); slowSend(py, true);
        slowReadBytes(RAMRD, k.raw[i], 5);
    }
    s_peek = k;
    busUp();
}

const LcdPeek& displayPeekResult() {
    return s_peek;
}

void displayApply(const LcdConfig& cfg) {
    s_shownValid = false;  // orientation or colours change: everything is drawn again
    s_cfg = cfg;
    if (s_spi) applyQuirks();
}

void displayPush(const uint16_t* frame) {
    if (!s_spi) return;
    // Most frames differ from the one on the glass in a few rows, or in none:
    // only the rows from the first changed to the last changed are sent. The
    // panel keeps its picture by itself, and a silent bus lets the chip sleep.
    if (!s_shown) s_shown = static_cast<uint16_t*>(heap_caps_malloc(kW * kH * 2, MALLOC_CAP_DEFAULT));
    int first = 0, last = kH - 1;
    if (s_shown && s_shownValid) {
        const size_t rowBytes = kW * 2;
        while (first < kH && std::memcmp(frame + first * kW, s_shown + first * kW, rowBytes) == 0) ++first;
        if (first == kH) return;  // nothing changed
        while (std::memcmp(frame + last * kW, s_shown + last * kW, rowBytes) == 0) --last;
    }
    const uint8_t x0 = uint8_t(s_cfg.offsetX), y0 = uint8_t(s_cfg.offsetY);
    for (int row = first; row <= last; row += kBandRows) {
        const int rows = std::min(kBandRows, last - row + 1);
        // The panel wants the high byte of each pixel first.
        const uint16_t* src = frame + row * kW;
        for (size_t i = 0; i < size_t(kW) * rows; ++i) {
            const uint16_t p = src[i];
            s_tx[2 * i] = uint8_t(p >> 8);
            s_tx[2 * i + 1] = uint8_t(p);
        }
        const uint8_t ca[] = {0, x0, 0, uint8_t(x0 + kW - 1)};
        const uint8_t ra[] = {0, uint8_t(y0 + row), 0, uint8_t(y0 + row + rows - 1)};
        command(CASET, ca);
        command(RASET, ra);
        command(RAMWR);
        sendPixels(size_t(kW) * rows * 2);
    }
    if (s_shown) {
        std::memcpy(s_shown + first * kW, frame + first * kW, size_t(last - first + 1) * kW * 2);
        s_shownValid = true;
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
    s_shownValid = false;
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
