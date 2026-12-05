// Persistent data: settings and Wi-Fi networks in NVS, the basemap in its own
// flash partition.
#pragma once

#include <cstddef>

#include "pr/basemap.h"
#include "pr/settings.h"

namespace storage {

void init();

// Returns false (leaving defaults in `s`) when nothing valid is stored.
bool loadSettings(pr::Settings& s);
void saveSettings(const pr::Settings& s);

struct WifiEntry {
    char ssid[33];
    char password[65];
};
constexpr int kMaxWifi = 5;
int loadWifi(WifiEntry* out, int cap);
void saveWifi(const WifiEntry* list, int count);

// Small fixed-size records owned by other modules (e.g. the display quirks).
bool loadBlob(const char* key, void* out, size_t len);
void saveBlob(const char* key, const void* data, size_t len);

// The basemap partition mapped into memory, or nullptr if it is missing.
// An SD card source would be returned from here as well.
pr::MapSource* openBasemap();

}  // namespace storage
