// Every text the device shows, in one place. To add a language, add a table
// in strings.cpp and switch on it in tr().
#pragma once

#include <cstdint>

namespace pr {

enum class Str : uint8_t {
    // map
    NoAircraft,
    NoLink,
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
    Aircraft,
    // pairing
    NewPhone,
    Code,
    PairLine1,
    PairLine2,
    Count
};

const char* tr(Str id);

}  // namespace pr
