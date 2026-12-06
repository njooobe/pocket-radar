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
    // pairing
    NewPhone,
    Code,
    PairLine1,
    PairLine2,
    Count
};

const char* tr(Str id);

// Makes a city name from a data service presentable: drops what follows the
// main name ("Bordeaux/Merignac" -> "Bordeaux") and uses the name in the
// interface language when it differs ("Munich" -> "MONACO"). Works in place.
void tidyCityName(char* name, unsigned cap);

}  // namespace pr
