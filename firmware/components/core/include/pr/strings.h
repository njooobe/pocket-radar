// Every text the device shows, in one place: a table per language in
// strings.cpp. To add a language, add it to Language and give it a table.
#pragma once

#include <cstdint>

namespace pr {

enum class Str : uint8_t {
    // map
    NoAircraft,
    NoLink,         // with the age of the data beside it, on one line
    OpenApp,        // what to do when nothing has ever been received
    DataAge,        // "DATA FROM" 12 "S AGO"
    AgeMinSuffix,
    AgeSecSuffix,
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
    HintPage,        // the side keys turn the pages about one aircraft
    HintMap,
    // the page about its route
    Flown,
    ToGo,
    TimeLeft,
    Arrival,
    // the aircraft's own page
    Kind,            // shown only for what is not an ordinary aeroplane
    KindSeaplane,
    KindAmphibian,
    KindHelicopter,
    KindGyrocopter,
    KindTiltrotor,
    Engines,
    EngineJet,
    EngineTurboprop,
    EngineTurbine,   // a helicopter's
    EnginePiston,
    EngineElectric,
    EngineElectricMany,  // after a number that is not one, where the language tells them apart
    EngineRocket,
    EnginesNone,     // a glider
    Weight,          // the class the type is in for the wake it leaves
    WeightLight,
    WeightMedium,
    WeightHeavy,
    WeightSuper,
    IcaoAddress,     // the 24 bits the transponder is known by
    TypeUnknown,
    // menu
    Menu,
    Place,
    Screen,
    FilterLabel,
    Info,
    PowerOff,
    DimAfter,       // menu: lower the light after a while without keys
    SleepAfter,     // menu: the display goes dark after...
    OffAfter,       // menu: the device switches itself off after...
    TrailsLabel,    // menu: whose path the map draws, behind and ahead
    TrailsSelected, // ... the selected aircraft's
    TrailsAll,      // ... a short one for all of them too
    TrailsRadar,    // ... dots behind and a line ahead, as on a controller's screen
    MapLook,        // menu: what the map shows, chosen with the map in sight
    RunwaysLabel,   // the runways on the map...
    RunwaysOff,
    RunwaysOn,
    RunwaysApproach, // ... with a dotted line out of each end of the long ones
    ReliefLabel,    // the shape of the land on the map (off is RunwaysOff's word)...
    ReliefShaded,   // ... as light and shadow
    ReliefTinted,   // ... and the high ground lighter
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
    LanguageLabel,  // menu: the language of the interface
    MoveMap,        // menu: move the map with the keys
    SavePlace,      // menu: keep the middle of the moved map as a place
    Moved,          // the place row while the map is away from the place
    PlaceSaved,
    PlacesFull,     // no room for another place
    // moving the map: what the side keys do to the arrow, and what OK does
    HintTurn,
    HintGo,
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
    MapCredit,       // whose data the map has: the license asks that it be said
    AircraftData,    // the tables that name the aircraft, as a file to download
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
    FromWifi,       // a file the device is downloading from the project's releases
    CardEject,
    CardMount,
    CardFormat,
    CardFormatSure, // the format row after the first OK: a second one erases everything
    CardFormatting,
    CardLooking,
    CardGetData,    // download what the project's list of files has new, over Wi-Fi
    CardGetting,    // the note while the download starts
    DataUpdated,
    DownloadFailed,
    DataLabel,      // the row that says whether there is something to download...
    DataChecking,   // ... the list is being read
    DataUpToDate,
    DataNew,        // followed by how much: "NEW 22 MB"
    DataNoAnswer,   // the list did not come
    DataFailed,     // the download asked from here did not get to its end
    Of,             // "MAP 1 OF 2"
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
    HintClose,      // under a route alert: any key closes it
    // firmware update
    Updating,
    UpdateWait,     // do not switch off
    UpdateFailed,
    Count
};

enum class Language : uint8_t { English = 0, Italian, Count };

// The language of tr() and cityName() from now on; the interface sets it from
// the settings.
void setLanguage(Language language);
Language language();
// A language's name in that language, as the menu shows it: someone who cannot
// read the current one still finds theirs.
const char* languageName(Language language);

const char* tr(Str id);

// The main part of a city name from a data service, without what follows it
// ("Bordeaux/Merignac" -> "Bordeaux", "Paris (Roissy)" -> "Paris"). In place.
void trimCityName(char* name, unsigned cap);

// A city's name in the interface language. The services write it in English;
// in Italian some differ ("Munich" -> "MONACO").
const char* cityName(const char* name);

}  // namespace pr
