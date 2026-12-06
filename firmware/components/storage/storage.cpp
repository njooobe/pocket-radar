#include "storage/storage.h"

#include <cstring>

#include "esp_log.h"
#include "esp_partition.h"
#include "nvs.h"
#include "nvs_flash.h"

namespace storage {

namespace {
constexpr char TAG[] = "storage";
constexpr char kNamespace[] = "radar";
}  // namespace

void init() {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS unusable (%s): erasing it", esp_err_to_name(err));
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
}

bool loadBlob(const char* key, void* out, size_t len) {
    nvs_handle_t h;
    if (nvs_open(kNamespace, NVS_READONLY, &h) != ESP_OK) return false;
    size_t stored = 0;
    bool ok = nvs_get_blob(h, key, nullptr, &stored) == ESP_OK && stored == len;
    if (ok) ok = nvs_get_blob(h, key, out, &stored) == ESP_OK;
    nvs_close(h);
    return ok;
}

void saveBlob(const char* key, const void* data, size_t len) {
    nvs_handle_t h;
    if (nvs_open(kNamespace, NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_set_blob(h, key, data, len) == ESP_OK) nvs_commit(h);
    else ESP_LOGE(TAG, "cannot save %s", key);
    nvs_close(h);
}

bool loadSettings(pr::Settings& s) {
    s.setDefaults();
    nvs_handle_t h;
    if (nvs_open(kNamespace, NVS_READONLY, &h) != ESP_OK) return false;
    uint8_t buf[pr::kSettingsMaxBytes];
    size_t len = sizeof buf;
    const bool found = nvs_get_blob(h, "settings", buf, &len) == ESP_OK;
    nvs_close(h);
    if (!found) return false;
    if (!pr::applySettings(s, buf, len)) ESP_LOGW(TAG, "stored settings were damaged: kept what was readable");
    return true;
}

void saveSettings(const pr::Settings& s) {
    uint8_t buf[pr::kSettingsMaxBytes];
    const size_t len = pr::encodeSettings(s, buf, sizeof buf);
    if (len) saveBlob("settings", buf, len);
}

int loadWifi(WifiEntry* out, int cap) {
    nvs_handle_t h;
    if (nvs_open(kNamespace, NVS_READONLY, &h) != ESP_OK) return 0;
    WifiEntry all[kMaxWifi];
    size_t len = sizeof all;
    int n = 0;
    if (nvs_get_blob(h, "wifi", all, &len) == ESP_OK) {
        n = int(len / sizeof(WifiEntry));
        if (n > cap) n = cap;
        for (int i = 0; i < n; ++i) {
            all[i].ssid[sizeof all[i].ssid - 1] = 0;
            all[i].password[sizeof all[i].password - 1] = 0;
            out[i] = all[i];
        }
    }
    nvs_close(h);
    return n;
}

void saveWifi(const WifiEntry* list, int count) {
    if (count > kMaxWifi) count = kMaxWifi;
    nvs_handle_t h;
    if (nvs_open(kNamespace, NVS_READWRITE, &h) != ESP_OK) return;
    if (count == 0) nvs_erase_key(h, "wifi");
    else nvs_set_blob(h, "wifi", list, size_t(count) * sizeof(WifiEntry));
    nvs_commit(h);
    nvs_close(h);
}

pr::MapSource* openBasemap() {
    const esp_partition_t* part = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, esp_partition_subtype_t(0x40), "basemap");
    if (!part) {
        ESP_LOGW(TAG, "no basemap partition");
        return nullptr;
    }
    const void* ptr = nullptr;
    esp_partition_mmap_handle_t handle;
    const esp_err_t err = esp_partition_mmap(part, 0, part->size, ESP_PARTITION_MMAP_DATA, &ptr, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "cannot map the basemap: %s", esp_err_to_name(err));
        return nullptr;
    }
    static pr::MemoryMapSource source(static_cast<const uint8_t*>(ptr), part->size);
    return &source;
}

}  // namespace storage
