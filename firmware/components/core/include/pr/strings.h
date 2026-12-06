// Every text the device shows, in one place. To add a language, add a table
// in strings.cpp and switch on it in tr().
#pragma once

#include <cstdint>

namespace pr {

enum class Str : uint8_t {
    // map
    NoAircraft,
    NoLink,
    OpenApp,        // what to do when nothing has ever been received
    PhoneAway,
    DataAge,        // prefix: "DATI DI"
    AgeMinSuffix,   // "MIN FA"
    AgeSecSuffix,   // "S FA"
    Loading,
    WifiConnecting,
    OnGround,
    // detail
    Altitude,
    Speed,
    Track,
    Climb,
    Descent,
    Distance,
    Registration,
    RouteUnknown,
    RouteSearching,
    HintOther,
    HintMap,
    // menu
    Menu,
    Place,
    Screen,
    FilterLabel,
    Info,
    PowerOff,
    DimAfter,       // menu: lower the light after a while without keys
    SleepAfter,     // menu: the display goes dark after...
    Never,
    UnitsLabel,
    UnitsAviation,
    UnitsMetric,
    UnitsNautical,
    DataEvery,      // menu: how often the aircraft are asked for
    Sound,
    SoundOff,
    SoundLow,
    SoundMid,
    SoundHigh,
    PhoneLabel,     // menu: when Bluetooth is on
    PhoneAlways,
    PhoneWhenNeeded,
    PhoneConnected, // info: the phone link right now
    PhoneWaiting,
    Update,         // menu: install the firmware found on the card
    FollowPhone,
    HintItem,
    HintChange,
    HintBack,
    FilterAll,
    FilterAirborne,
    FilterHigh,
    FilterLow,
    // info
    Link,
    LinkWifi,
    LinkPhone,
    LinkNone,
    Network,
    Address,
    Battery,
    Version,
    MapData,
    Present,
    Missing,
    MapOnCard,      // the map in use is the one on the SD card
    Card,
    CardBad,        // a card that is not FAT32
    Aircraft,
    // card
    CardState,
    CardReady,
    CardEjected,    // taken out of use on request: it can be removed
    CardTotal,
    CardFree,
    FromPhone,      // a file the phone is copying to the card
    CardEject,
    CardMount,
    CardFormat,
    CardFormatSure, // the format row after the first OK: a second one erases everything
    CardFormatting,
    CardLooking,
    HintDo,
    HintConfirm,
    // pairing
    NewPhone,
    Code,
    PairLine1,
    PairLine2,
    // alerts
    Overhead,       // an aircraft is passing close
    Emergency,
    // firmware update
    Updating,
    UpdateWait,     // do not switch off
    UpdateFailed,
    Count
};

const char* tr(Str id);

// Makes a city name from a data service presentable: drops what follows the
// main name ("Bordeaux/Merignac" -> "Bordeaux") and uses the name in the
// interface language when it differs ("Munich" -> "MONACO"). Works in place.
void tidyCityName(char* name, unsigned cap);

}  // namespace pr
