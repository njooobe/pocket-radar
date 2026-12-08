// The SD card in the slot on the back of the display. Either on the display's
// SPI bus (same clock and data-out wires, its own data-in (MISO) and select
// (CS)), or, with PR_SD_PIN_SCK and PR_SD_PIN_MOSI set, on two wires of its
// own and the chip's other SPI controller.
//
// Two things matter on a shared bus. A card that has just been powered listens
// in its native mode, where the select wire means nothing: the display's
// pixels could look like commands to it, and it would answer on the display's
// data wire. So the card is put in SPI mode by hand before anything else
// (sdEarly). And the display driver frees the bus now and then to ask the
// panel a question: the card is unmounted before and mounted again after.
#include <cstdio>
#include <cstring>
#include <mutex>
#include <sys/stat.h>

#include "board/board.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "sd_internal.h"
#include "sdkconfig.h"

#ifdef CONFIG_PR_SD_ENABLE
#include "driver/sdspi_host.h"
#include "driver/spi_master.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#endif

namespace board {

#ifdef CONFIG_PR_SD_ENABLE

namespace {

constexpr char TAG[] = "sd";
constexpr gpio_num_t kCs = gpio_num_t(CONFIG_PR_SD_PIN_CS), kMiso = gpio_num_t(CONFIG_PR_SD_PIN_MISO),
                     kSck = gpio_num_t(kSdOwnWires ? CONFIG_PR_SD_PIN_SCK : CONFIG_PR_LCD_PIN_SCK),
                     kMosi = gpio_num_t(kSdOwnWires ? CONFIG_PR_SD_PIN_MOSI : CONFIG_PR_LCD_PIN_MOSI);
// On its own wires the card has the chip's other SPI controller to itself.
constexpr spi_host_device_t kHost = kSdOwnWires ? SPI3_HOST : SPI2_HOST;
constexpr uint32_t kHalfBitUs = 5;  // 100 kHz: cards start slowly

std::recursive_mutex s_mutex;  // one user of the card at a time, mounting included
sdmmc_card_t* s_card = nullptr;
SdInfo s_info;                 // under s_mutex
// What sdInfo() hands out: a copy of s_info, renewed whenever s_mutex is let
// go after a change, under a lock of its own. The task that draws asks for it
// every frame: it must not wait for a block being written, a format or the free
// space being counted.
std::mutex s_shownMutex;
SdInfo s_shown;
bool s_busUp = false;
int s_speedKhz = CONFIG_PR_SD_SPI_KHZ;  // of the next mount
bool s_wanted = false;         // mount again whenever the bus comes back
void (*s_unmountHook)() = nullptr;

void publish() {
    std::lock_guard<std::mutex> lock(s_shownMutex);
    s_shown = s_info;
}

// The card held by something that may change its state: on the way out the
// new state goes to sdInfo().
class Changing {
public:
    Changing() { s_mutex.lock(); }
    ~Changing() {
        publish();
        s_mutex.unlock();
    }
    Changing(const Changing&) = delete;
    Changing& operator=(const Changing&) = delete;
};

// One byte out and one in, by hand: data changes while the clock is low and
// is read on the rising edge.
uint8_t slowByte(uint8_t out) {
    uint8_t in = 0;
    for (int bit = 7; bit >= 0; --bit) {
        gpio_set_level(kMosi, (out >> bit) & 1);
        esp_rom_delay_us(kHalfBitUs);
        gpio_set_level(kSck, 1);
        in = uint8_t(in << 1 | gpio_get_level(kMiso));
        esp_rom_delay_us(kHalfBitUs);
        gpio_set_level(kSck, 0);
    }
    return in;
}

// How the file system is used, and made when the owner asks for a format.
esp_vfs_fat_mount_config_t mountConfig(bool formatIfNeeded) {
    esp_vfs_fat_mount_config_t mount = VFS_FAT_MOUNT_DEFAULT_CONFIG();
    mount.format_if_mount_failed = formatIfNeeded;  // only on request: the card is the owner's
    // Open at once at most: the map, the log, a file from the phone or the
    // computer, the firmware being read, and one to spare.
    mount.max_files = 6;
    // Clusters of 32 KB, as the SD association recommends from 4 to 32 GB:
    // without it a format would make them as small as a sector, and the
    // allocation table would grow 64 times larger and slower.
    mount.allocation_unit_size = 32 * 1024;
    return mount;
}

bool mountLocked(bool formatIfNeeded = false) {
    if (s_card) return true;
    if (!s_busUp) return false;
    s_info.ejected = false;
    // The driver tells at length how it found out what kind of card this is.
    esp_log_level_set("sdspi_transaction", ESP_LOG_WARN);
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = kHost;
    host.max_freq_khz = s_speedKhz;
    sdspi_device_config_t dev = SDSPI_DEVICE_CONFIG_DEFAULT();
    dev.host_id = kHost;
    dev.gpio_cs = kCs;
    const esp_vfs_fat_mount_config_t mount = mountConfig(formatIfNeeded);
    const esp_err_t err = esp_vfs_fat_sdspi_mount(kSdRoot, &host, &dev, &mount, &s_card);
    if (err != ESP_OK) {
        s_card = nullptr;
        s_info.error = int(err);
        // ESP_FAIL is the driver's way of saying "a card, but no FAT file system on it".
        s_info.state = err == ESP_FAIL ? SdState::Unreadable : SdState::NoCard;
        if (err == ESP_FAIL) {
            ESP_LOGW(TAG, "a card answers but it holds no FAT32 file system (exFAT is not read)");
        } else if (s_info.answered) {
            ESP_LOGW(TAG, "the card answered at start but could not be set up: %s", esp_err_to_name(err));
        } else {
            ESP_LOGI(TAG, "no card (%s)", esp_err_to_name(err));
        }
        return false;
    }
    s_info.state = SdState::Mounted;
    s_info.error = 0;
    s_info.sizeMb = uint32_t(uint64_t(s_card->csd.capacity) * s_card->csd.sector_size / (1024 * 1024));
    snprintf(s_info.name, sizeof s_info.name, "%s", s_card->cid.name);
    ++s_info.mounts;
    ESP_LOGI(TAG, "card \"%s\", %u MB, at %s", s_info.name, unsigned(s_info.sizeMb), kSdRoot);
    return true;
}

void unmountLocked() {
    if (!s_card) return;
    if (s_unmountHook) s_unmountHook();
    esp_vfs_fat_sdcard_unmount(kSdRoot, s_card);
    s_card = nullptr;
    s_info.state = SdState::NoCard;
}

}  // namespace

void sdEarly() {
    gpio_hold_dis(kCs);  // it was held high through the power-off sleep
    gpio_set_level(kCs, 1);
    gpio_config_t io = {};
    io.mode = GPIO_MODE_OUTPUT;
    io.pin_bit_mask = 1ULL << kCs;
    gpio_config(&io);
    gpio_set_level(kCs, 1);
    if (kSdOwnWires) {  // the display made its own pins outputs, not these
        io.pin_bit_mask = (1ULL << kSck) | (1ULL << kMosi);
        gpio_config(&io);
        gpio_set_level(kSck, 0);
    }
    io.mode = GPIO_MODE_INPUT;
    io.pull_up_en = GPIO_PULLUP_ENABLE;  // with no card the line reads ones: "nobody"
    io.pin_bit_mask = 1ULL << kMiso;
    gpio_config(&io);

    // "Go idle" with the select wire low is what switches a card to SPI mode.
    // It answers 01. Asked a few times: a card caught in the middle of
    // something by a restart needs a moment to drop it.
    static const uint8_t kGoIdle[] = {0x40, 0x00, 0x00, 0x00, 0x00, 0x95};
    uint8_t answer = 0xFF;
    for (int attempt = 0; attempt < 3 && answer != 0x01; ++attempt) {
        for (int i = 0; i < 10 + attempt * 60; ++i) slowByte(0xFF);  // 80 clocks to wake up, more to let go
        gpio_set_level(kCs, 0);
        for (uint8_t b : kGoIdle) slowByte(b);
        answer = 0xFF;
        for (int i = 0; i < 10 && (answer & 0x80); ++i) answer = slowByte(0xFF);
        gpio_set_level(kCs, 1);
        slowByte(0xFF);  // eight more clocks: the card releases its line
    }
    s_info.answered = answer == 0x01;
    s_info.firstAnswer = answer;
    gpio_set_level(kMosi, 1);
    publish();
}

void sdBusDown() {
    if (kSdOwnWires) return;  // the display's bus is not the card's
    Changing card;
    unmountLocked();
    s_busUp = false;
}

void sdBusUp() {
    Changing card;
    if (kSdOwnWires) {
        if (s_busUp) return;  // made once, and it stays
        spi_bus_config_t bus = {};
        bus.sclk_io_num = kSck;
        bus.mosi_io_num = kMosi;
        bus.miso_io_num = kMiso;
        bus.quadwp_io_num = -1;
        bus.quadhd_io_num = -1;
        ESP_ERROR_CHECK(spi_bus_initialize(kHost, &bus, SPI_DMA_CH_AUTO));
    }
    s_busUp = true;
    gpio_set_pull_mode(kMiso, GPIO_PULLUP_ONLY);  // the bus driver configured the pin without one
    if (s_wanted) mountLocked();
}

void sdBeforeSleep() {
    {
        Changing card;
        s_wanted = false;
        unmountLocked();
    }
    gpio_set_level(kCs, 1);
    gpio_set_direction(kCs, GPIO_MODE_OUTPUT);
    gpio_hold_en(kCs);
}

bool sdMount() {
    Changing card;
    s_wanted = true;
    return mountLocked();
}

void sdUnmount() {
    Changing card;
    s_wanted = false;
    s_info.ejected = s_card != nullptr;
    unmountLocked();
}

SdInfo sdInfo() {
    std::lock_guard<std::mutex> lock(s_shownMutex);
    return s_shown;
}

void sdOnUnmount(void (*hook)()) {
    s_unmountHook = hook;
}

bool sdUse() {
    s_mutex.lock();
    if (s_card) return true;
    s_mutex.unlock();
    return false;
}

void sdDone() {
    s_mutex.unlock();
}

void sdSetSpeedKhz(int khz) {
    Changing card;
    s_speedKhz = khz >= 100 && khz <= 40000 ? khz : CONFIG_PR_SD_SPI_KHZ;
}

int sdSpeedKhz() {
    if (!sdUse()) return 0;
    const int khz = s_card->real_freq_khz;
    sdDone();
    return khz;
}

bool sdFreeMb(uint32_t& freeMb) {
    if (!sdUse()) return false;
    uint64_t total = 0, free = 0;
    const bool ok = esp_vfs_fat_info(kSdRoot, &total, &free) == ESP_OK;
    sdDone();
    freeMb = uint32_t(free / (1024 * 1024));
    return ok;
}

bool sdFormat() {
    Changing card;
    if (!s_busUp) return false;
    s_wanted = true;
    if (!s_card && !mountLocked()) {
        // A card without a FAT32 file system (exFAT, or none): mounting it with
        // the permission to format formats it. (An ejected card mounts above,
        // and is formatted below like any other.)
        const bool ok = mountLocked(true);
        if (ok) ESP_LOGI(TAG, "card formatted");
        return ok;
    }
    if (s_unmountHook) s_unmountHook();  // the files in use are about to vanish
    esp_vfs_fat_mount_config_t mount = mountConfig(false);
    const esp_err_t err = esp_vfs_fat_sdcard_format_cfg(kSdRoot, s_card, &mount);
    // If the new file system could not be mounted afterwards, the driver lets
    // go of the card by itself and still says ESP_OK: look before trusting it.
    struct stat info;
    if (stat(kSdRoot, &info) != 0) {
        ESP_LOGW(TAG, "the card is no longer mounted after the format");
        s_card = nullptr;
        s_info.state = SdState::NoCard;
        return mountLocked();
    }
    if (err != ESP_OK) {
        s_info.error = int(err);
        ESP_LOGW(TAG, "format failed: %s", esp_err_to_name(err));
        return false;
    }
    ESP_LOGI(TAG, "card formatted");
    return true;
}

#else  // no card slot on this board

void sdEarly() {}
void sdBusDown() {}
void sdBusUp() {}
void sdBeforeSleep() {}
bool sdMount() { return false; }
void sdUnmount() {}
SdInfo sdInfo() { return {}; }
void sdOnUnmount(void (*)()) {}
bool sdUse() { return false; }
void sdDone() {}
void sdSetSpeedKhz(int) {}
int sdSpeedKhz() { return 0; }
bool sdFreeMb(uint32_t&) { return false; }
bool sdFormat() { return false; }

#endif

}  // namespace board
