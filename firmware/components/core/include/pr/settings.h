// User settings and their TLV encoding. The same encoding is stored in flash
// and travels over Bluetooth, so there is a single format to keep compatible.
#pragma once

#include <cstddef>
#include <cstdint>

#include "pr/geo.h"
#include "pr/strings.h"

namespace pr {

struct Place {
    // As long as a name on the map: a place can be named after one.
    static constexpr size_t kNameMax = 22;  // bytes of UTF-8
    char name[kNameMax + 1] = {};
    LatLon pos;
};

// Makes `name` (a buffer of Place::kNameMax + 1 bytes) unlike the names of the
// first `count` of `places`: "ROME" taken, it becomes "ROME 2", then "ROME 3",
// cut to leave room for the number. Capitals and small letters are the same
// name: the display writes them alike.
void uniquePlaceName(char* name, const Place* places, int count);

enum class Filter : uint8_t { All = 0, Airborne, High, Low, Count };
// Whose path the map draws: where it has been, and where it will be if it keeps going.
enum class Trails : uint8_t {
    Selected = 0,  // the selected aircraft's: a line behind, a dashed one ahead with a mark at each minute
    All,           // that, and a short tail behind every other aircraft
    Radar,         // that, and for every other aircraft dots behind and a short line ahead
    Count
};
// The runways on the map, from the views close enough to see them.
enum class Runways : uint8_t {
    Off = 0,
    On,        // every runway the map knows
    Approach,  // that, and a dotted line out of each end of the long ones: where aircraft line up to land
    Count
};
// The shape of the land on the map, when the SD card has the relief.
enum class ReliefStyle : uint8_t {
    Off = 0,
    Shaded,  // the slopes lit from the north-west
    Tinted,  // that, and the high ground lighter
    Count
};
enum class Units : uint8_t {
    Aviation = 0,  // km, knots, feet
    Metric,        // km, km/h, metres
    Nautical,      // NM, knots, feet
    Count
};

constexpr int kZoomCount = 8;
constexpr double kMaxLat = 85.0;  // how far north or south a place, or the view, may be
float zoomWidthKm(int zoom);  // 0 = widest
int zoomScaleBarKm(int zoom);

// The times one can choose for the light to be lowered, for the display to
// rest and for the device to switch itself off, in seconds without a key.
// 0 = never: it comes after the longest.
constexpr uint16_t kDimSteps[] = {0, 30, 60, 120, 300};
constexpr uint16_t kSleepSteps[] = {0, 60, 120, 300, 600, 1200};
constexpr uint16_t kOffSteps[] = {0, 300, 600, 900, 1200, 1800};

struct Settings {
    static constexpr int kMaxPlaces = 6;
    static constexpr uint8_t kFollowPhone = 0xFF;

    Place places[kMaxPlaces];
    uint8_t placeCount = 0;
    uint8_t activePlace = 0;       // index into places, or kFollowPhone
    uint8_t zoom = 2;
    uint8_t brightness = 70;       // percent
    Filter filter = Filter::All;
    Units units = Units::Aviation;
    Trails trails = Trails::Selected;
    Runways runways = Runways::Approach;
    ReliefStyle relief = ReliefStyle::Shaded;
    // Without a key pressed for this long the device switches itself off, as
    // with its key: for a battery left on. 0 = never.
    uint16_t offAfterSec = 0;
    // Without a key pressed for this long the display rests; 0 = never. Always
    // sooner than the device switches off: sanitize() shortens it if not.
    uint16_t screenTimeoutSec = 0;
    // Without a key pressed for this long the light drops to half the
    // brightness (a quarter of its current): it is what draws most. 0 = never.
    // Always sooner than the display rests, or than the device switches off.
    uint16_t dimAfterSec = 30;
    uint8_t refreshSec = 8;
    uint8_t volume = 60;           // percent; 0 = silent
    bool alertOverhead = true;     // a sound when an aircraft passes close overhead
    bool alertEmergency = true;    // a sound when an aircraft in view declares an emergency
    // Bluetooth costs the chip half of what it draws. false: it is on only when
    // the phone is needed (no working Wi-Fi, following the phone) or let in
    // (the menu is open, the device has just been switched on). Always on as
    // it starts: an app that does not find the device looks broken, and the
    // hours it costs are there for whoever asks for them.
    bool phoneAlways = true;
    Language language = Language::English;
    char timezone[40] = "CET-1CEST,M3.5.0,M10.5.0/3";  // POSIX TZ string

    // What the lowered light must come before: the display resting, or with a
    // display that never rests the device switching off. 0 = nothing.
    uint16_t dimLimitSec() const { return screenTimeoutSec ? screenTimeoutSec : offAfterSec; }

    void setDefaults();
    // Makes every field legal (used after loading or receiving a configuration).
    void sanitize();
};

// TLV tags. Unknown tags are skipped, so old firmware accepts newer configurations.
namespace tlv {
constexpr uint8_t kBrightness = 1;     // u8 percent
constexpr uint8_t kScreenTimeout = 2;  // u16 seconds
constexpr uint8_t kRefresh = 3;        // u8 seconds
constexpr uint8_t kUnits = 4;          // u8
constexpr uint8_t kFilter = 5;         // u8
constexpr uint8_t kZoom = 6;           // u8
constexpr uint8_t kActivePlace = 7;    // u8, 0xFF = follow phone
constexpr uint8_t kPlacesClear = 8;    // empty
constexpr uint8_t kPlace = 9;          // i32 lat*1e5, i32 lon*1e5, name (1..22 bytes)
constexpr uint8_t kTimezone = 10;      // POSIX TZ string, 1..39 bytes
constexpr uint8_t kVolume = 11;        // u8 percent, 0 = silent
constexpr uint8_t kAlerts = 12;        // u8 bits: 1 overhead, 2 emergency
constexpr uint8_t kPhoneLink = 13;     // u8: 0 = Bluetooth only when needed, 1 = always on
constexpr uint8_t kDimAfter = 14;      // u16 seconds without keys before the light is lowered; 0 = never
constexpr uint8_t kLanguage = 15;      // u8: 0 English, 1 Italian
constexpr uint8_t kWifiClear = 16;     // empty
constexpr uint8_t kWifiAdd = 17;       // u8 ssidLen, ssid, password
constexpr uint8_t kWifiSsid = 18;      // ssid (device -> phone listing only)
constexpr uint8_t kWifiRemove = 19;    // ssid of the network to forget
constexpr uint8_t kOffAfter = 20;      // u16 seconds without keys before the device switches itself off; 0 = never
constexpr uint8_t kTrails = 21;        // u8, a Trails
constexpr uint8_t kRunways = 22;       // u8, a Runways
constexpr uint8_t kRelief = 23;        // u8, a ReliefStyle
}  // namespace tlv

// Receives the Wi-Fi entries found in a configuration. Passwords never go back out.
class WifiSink {
public:
    virtual ~WifiSink() = default;
    virtual void wifiClear() = 0;
    virtual void wifiAdd(const char* ssid, const char* password) = 0;
    virtual void wifiRemove(const char* ssid) = 0;
};

// Writes the settings as TLVs. Returns the number of bytes, or 0 if `cap` is too small.
size_t encodeSettings(const Settings& s, uint8_t* out, size_t cap);
// Room enough for any settings: six places with the longest names, the longest
// time zone (a test holds encodeSettings() to it).
constexpr size_t kSettingsMaxBytes = 320;
// Applies TLVs to `s`. Returns false if the data is malformed (settings stay sane either way).
bool applySettings(Settings& s, const uint8_t* data, size_t len, WifiSink* wifi = nullptr);

// Little-endian helpers shared by the codecs.
void put16(uint8_t* p, uint16_t v);
void put32(uint8_t* p, uint32_t v);
uint16_t get16(const uint8_t* p);
uint32_t get32(const uint8_t* p);

}  // namespace pr
