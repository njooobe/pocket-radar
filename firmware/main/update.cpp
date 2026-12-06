// A new firmware from the SD card: pocket-radar/firmware.bin (the file the
// build produces, build/pocket_radar.bin, under that name).
//
// The flash holds two copies of the firmware. The new one is written over the
// copy that is not running, checked, and started at the next boot; if it does
// not get as far as drawing its interface, the bootloader goes back to the
// old one by itself.
#include <cstdio>
#include <cstring>

#include "app.h"
#include "board/board.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace app {

namespace {

constexpr char TAG[] = "update";
volatile int s_percent = -1;      // -1: no installation running
volatile bool s_failed = false;
char s_waiting[12] = "";          // version of the firmware waiting on the card ("": none)

void file(char* out, size_t cap) {
    snprintf(out, cap, "%s/%s/firmware.bin", board::kSdRoot, kCardFolder);
}

// The description every ESP-IDF firmware carries near its start.
bool readDescription(FILE* f, esp_app_desc_t& desc) {
    const long at = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
    if (fseek(f, at, SEEK_SET) != 0 || fread(&desc, 1, sizeof desc, f) != sizeof desc) return false;
    desc.version[sizeof desc.version - 1] = 0;
    desc.project_name[sizeof desc.project_name - 1] = 0;
    return desc.magic_word == ESP_APP_DESC_MAGIC_WORD;
}

bool install() {
    char name[80];
    file(name, sizeof name);
    // The card is held one piece at a time, not for the whole installation:
    // whoever draws the screen asks about the card at every frame.
    if (!board::sdUse()) return false;
    FILE* f = fopen(name, "rb");
    board::sdDone();
    bool ok = false;
    esp_ota_handle_t handle = 0;
    const esp_partition_t* target = esp_ota_get_next_update_partition(nullptr);
    uint8_t* chunk = static_cast<uint8_t*>(malloc(16 * 1024));
    do {
        if (!f || !target || !chunk) break;
        esp_app_desc_t desc;
        if (!board::sdUse()) break;
        const bool mine = readDescription(f, desc) && !strcmp(desc.project_name, esp_app_get_description()->project_name);
        fseek(f, 0, SEEK_END);
        const long size = ftell(f);
        fseek(f, 0, SEEK_SET);
        board::sdDone();
        if (!mine) {
            ESP_LOGW(TAG, "firmware.bin is not a Pocket Radar firmware");
            break;
        }
        if (size <= 0 || size > long(target->size)) {
            ESP_LOGW(TAG, "firmware.bin is %ld bytes: it does not fit (%u)", size, unsigned(target->size));
            break;
        }
        ESP_LOGW(TAG, "installing %s (%ld bytes) into %s", desc.version, size, target->label);
        if (esp_ota_begin(target, size_t(size), &handle) != ESP_OK) break;
        long done = 0;
        bool wrote = true;
        while (wrote && done < size) {
            if (!board::sdUse()) break;  // the card went away
            const size_t n = fread(chunk, 1, 16 * 1024, f);
            board::sdDone();
            if (n == 0) break;
            wrote = esp_ota_write(handle, chunk, n) == ESP_OK;
            done += long(n);
            s_percent = int(done * 100 / size);
        }
        if (!wrote || done != size) {
            ESP_LOGW(TAG, "stopped at %ld of %ld bytes", done, size);
            esp_ota_abort(handle);
            break;
        }
        // Checks the whole image (checksum and hash) before it is trusted.
        esp_err_t err = esp_ota_end(handle);
        if (err == ESP_OK) err = esp_ota_set_boot_partition(target);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "the new firmware did not pass the check (%s): nothing changes", esp_err_to_name(err));
            break;
        }
        ok = true;
    } while (false);
    if (f) fclose(f);
    free(chunk);
    return ok;
}

void task(void*) {
    if (install()) {
        s_percent = 100;
        ESP_LOGW(TAG, "installed: restarting");
        cardLogNow();
        vTaskDelay(pdMS_TO_TICKS(1500));  // time to read "100%"
        {
            std::lock_guard<std::mutex> lock(state().mutex);
            settingsFlush();
        }
        esp_restart();
    }
    s_failed = true;
    vTaskDelay(pdMS_TO_TICKS(4000));  // the interface shows the failure for a moment
    s_failed = false;
    s_percent = -1;
    vTaskDelete(nullptr);
}

}  // namespace

bool updateAvailable(char* version, size_t cap) {
    if (version && cap) version[0] = 0;
    if (!board::sdUse()) return false;
    char name[80];
    file(name, sizeof name);
    bool available = false;
    if (FILE* f = fopen(name, "rb")) {
        esp_app_desc_t desc;
        const esp_app_desc_t* mine = esp_app_get_description();
        if (readDescription(f, desc) && !strcmp(desc.project_name, mine->project_name) &&
            memcmp(desc.app_elf_sha256, mine->app_elf_sha256, sizeof desc.app_elf_sha256) != 0) {
            // Not the one that was installed and did not start: offering it
            // again would only repeat the round trip.
            esp_app_desc_t bad;
            const esp_partition_t* invalid = esp_ota_get_last_invalid_partition();
            const bool failedBefore = invalid && esp_ota_get_partition_description(invalid, &bad) == ESP_OK &&
                                      memcmp(desc.app_elf_sha256, bad.app_elf_sha256, sizeof desc.app_elf_sha256) == 0;
            if (!failedBefore) {
                available = true;
                if (version && cap) snprintf(version, cap, "%s", desc.version);
            }
        }
        fclose(f);
    }
    board::sdDone();
    return available;
}

void updateLook() {
    char v[sizeof s_waiting];
    if (!updateAvailable(v, sizeof v)) v[0] = 0;
    else if (!v[0]) snprintf(v, sizeof v, "?");
    memcpy(s_waiting, v, sizeof s_waiting);
}

const char* updateWaiting() {
    return s_waiting;
}

bool updateStart() {
    if (s_percent >= 0) return false;  // already running
    if (!updateAvailable(nullptr, 0)) return false;
    s_percent = 0;
    s_failed = false;
    return xTaskCreate(task, "update", 8192, nullptr, 3, nullptr) == pdPASS;
}

int updatePercent() {
    return s_failed ? -2 : s_percent;
}

void updateConfirm() {
    // Called once the interface is up: this firmware works, keep it. (Without
    // this call the bootloader would return to the previous one at the next start.)
    esp_ota_img_states_t state;
    const esp_partition_t* running = esp_ota_get_running_partition();
    if (esp_ota_get_state_partition(running, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY) {
#if CONFIG_PR_TEST_BAD_FIRMWARE
        ESP_LOGW(TAG, "test firmware: stopping before the confirmation, the previous one must come back");
        vTaskDelay(pdMS_TO_TICKS(1000));
        esp_restart();
#endif
        esp_ota_mark_app_valid_cancel_rollback();
        ESP_LOGW(TAG, "new firmware %s confirmed", version());
    }
    esp_app_desc_t bad;
    const esp_partition_t* invalid = esp_ota_get_last_invalid_partition();
    if (invalid && esp_ota_get_partition_description(invalid, &bad) == ESP_OK) {
        ESP_LOGI(TAG, "the firmware installed last (%s) did not start: this is the one from before", bad.version);
    }
}

void updatePrint() {
    const esp_partition_t* running = esp_ota_get_running_partition();
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    esp_ota_get_state_partition(running, &state);
    const char* said = state == ESP_OTA_IMG_PENDING_VERIFY ? "appena installato, non ancora confermato" : "confermato";
    printf("in uso        %s, nella metà %s (%s)\n", version(), running ? running->label : "?", said);
    esp_app_desc_t bad;
    const esp_partition_t* invalid = esp_ota_get_last_invalid_partition();
    if (invalid && esp_ota_get_partition_description(invalid, &bad) == ESP_OK) {
        printf("non partito   %s (nella metà %s): è tornato quello di prima\n", bad.version, invalid->label);
    }
}

}  // namespace app
