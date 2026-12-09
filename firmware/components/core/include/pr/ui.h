// The whole user interface: screens, key handling and drawing.
// It only talks to the outside world through Host and Status, so the firmware
// and the PC simulator run exactly the same code.
#pragma once

#include <cstdint>
#include <memory>

#include "pr/basemap.h"
#include "pr/aircraft_info.h"
#include "pr/canvas.h"
#include "pr/data_list.h"
#include "pr/route_alerts.h"
#include "pr/settings.h"
#include "pr/theme.h"
#include "pr/traffic.h"

namespace pr {

constexpr int kScreenW = 128;
constexpr int kScreenH = 160;

enum class Key : uint8_t { Left, Ok, Right, OkLong, Sides };  // Sides: both side keys together
enum class LinkKind : uint8_t { None, Wifi, Phone };

// What the platform knows right now. Filled in before every frame.
struct Status {
    LinkKind link = LinkKind::None;  // where traffic data comes from
    bool wifiConnecting = false;
    bool phoneConnected = false;
    int8_t batteryPct = -1;          // -1 = unknown or no battery
    bool charging = false;
    bool timeValid = false;
    uint8_t hour = 0, minute = 0;
    bool hasData = false;            // at least one traffic snapshot arrived
    uint32_t dataAgeSec = 0;         // age of the latest snapshot
    uint32_t passkey = 0;            // non-zero while pairing: shown full screen
    int8_t updatePercent = -1;       // a firmware is being installed: 0..100 (-2: it failed)
    const char* updateVersion = "";  // a firmware waiting on the card: its version ("" = none)
    bool mapOk = false;
    bool mapOnCard = false;          // the map in use comes from the SD card
    int32_t cardMb = -1;             // size of the SD card in MiB; -1 no card, -2 a card that cannot be read, -3 ejected
    int32_t cardFreeMb = -1;         // free space on it, -1 not known
    int8_t cardIncomingPct = -1;     // a file coming to the card: how much of it is there (-1: none)
    bool cardIncomingFromWifi = false;  // ... and the device downloads it over Wi-Fi (otherwise the phone sends it)
    // The files the project's list offers for the card (pr/data_list.h).
    DataNews dataNews = DataNews::Unknown;
    uint32_t dataNewKb = 0;          // how much there is to download, when something is new
    DataFile dataFile = DataFile::Map;  // while the device downloads: which file...
    uint8_t dataFileNo = 0;          // ... the first, the second...
    uint8_t dataFileCount = 0;       // ... of how many
    uint8_t dataDownloadsEnded = 0;  // downloads asked from the menu or the phone that ended: one more says the latest did...
    bool dataDownloadOk = false;     // ... and how it went
    const char* ssid = "";
    const char* ip = "";
    const char* version = "";
};

// Whether the map has the no-connection line over its top. Joining Wi-Fi
// before any data is not that yet: it has its own small note.
inline bool noLinkNotice(const Status& st) {
    return st.link == LinkKind::None && (st.hasData || !st.wifiConnecting);
}

// Things the interface asks the platform to do.
enum class Alert : uint8_t { Overhead, Emergency };

class Host {
public:
    virtual ~Host() = default;
    virtual void viewChanged() {}                                   // centre or zoom moved: fetch again
    virtual void requestRoute(const char* callsign) { (void)callsign; }
    virtual void setBacklight(uint8_t percent) { (void)percent; }
    virtual void powerOff() {}
    virtual void settingsChanged() {}                               // persist them
    virtual void installUpdate() {}                                 // the firmware waiting on the card
    virtual void cardEject() {}                                     // stop using the card: it can be taken out
    virtual void cardMount() {}                                     // use it again
    virtual void cardFormat() {}                                    // erase it and give it a FAT32 file system
    virtual void cardCheckData() {}                                 // read the list of files to download: Status::dataNews follows
    virtual void cardGetData() {}                                   // download onto it what the list has new, over Wi-Fi
    virtual void soundPreview() {}                                  // the volume changed: let it be heard
    virtual void alert(Alert kind) { (void)kind; }                  // something worth a sound just appeared
    virtual void requestAlertRoute(const char* callsign) { (void)callsign; }  // a route for the route alerts (paced by the host)
};

class PlaneSprites;

class Ui {
public:
    // Move: the map, with the side keys moving it (from the menu).
    // Look: the map, with the keys choosing what it shows (from the menu).
    // Aircraft: what the selected aircraft is, after the page of its flight.
    enum class Screen : uint8_t { Map, Detail, Menu, Info, Card, Move, Look, Aircraft, Route };

    Ui(Settings& settings, Traffic& traffic, RouteCache& routes, Basemap* map, Host& host);
    ~Ui();

    void key(Key k, uint32_t nowMs);
    void render(Canvas& fb, const Status& status, uint32_t nowMs);

    // The tables that say what a type of aircraft is and whose a callsign is, or
    // nullptr when there are none (no card, no file): the aircraft's page then
    // shows what the transponder says. They may come and go with the card.
    void setAircraftInfo(const AircraftInfo* info) { info_ = info; }
    // The rules of the route alerts, or nullptr for none. They stay the
    // platform's: the interface reads them under the same lock as the settings.
    void setRouteAlerts(const RouteAlerts* alerts) { alerts_ = alerts; }
    // A route alert is on the screen: the next key only closes it.
    bool routeAlertOnScreen() const { return routeWatch_.hasNote() && !updating_ && !pairing_; }
    const char* routeAlertText() const { return routeWatch_.hasNote() ? routeWatch_.note().label : ""; }

    // The place chosen, or where the phone is: what "overhead" and a flight's
    // distance refer to.
    LatLon here() const;
    // The middle of the view: here(), unless the map was moved away with the keys.
    LatLon center() const;
    bool moved() const { return moved_; }
    View view() const;
    // Radius the data source has to cover to fill the screen, around queryCenter().
    float queryRadiusKm() const;
    // Where the data source has to look: the middle of the map, or the user
    // while the display sleeps and the route alerts watch.
    LatLon queryCenter() const;
    // The display sleeps, but the route alerts are on with a rule: the
    // aircraft still come, every RouteAlertWatch::kAsleepEverySec, from
    // RouteAlertWatch::kRadiusAsleepKm around the user.
    bool routeAlertsWatchAsleep() const { return asleep_ && alerts_ && alerts_->active(); }

    void setPhoneLocation(const LatLon& p);
    void clearPhoneLocation();
    bool followingPhone() const;
    // Call after changing Settings from outside (app, console).
    void invalidate();

    // How long the platform may wait before the next frame when no key is
    // pressed: until the fastest aircraft can have moved half a pixel.
    uint32_t framePeriodMs() const;

    bool displayOn() const { return !asleep_; }
    // What the light should be at now: off asleep, lowered after a while
    // without keys, otherwise the brightness of the settings.
    uint8_t backlightNow() const;
    // With the menu or the information screen open, the phone is let in even
    // when Bluetooth is otherwise resting: opening the menu is how one says
    // "I want to use the app now".
    bool doorOpen() const {
        return !asleep_ && (screen_ == Screen::Menu || screen_ == Screen::Info || screen_ == Screen::Card);  // not Look: it is the map
    }
    Screen screen() const { return screen_; }
    uint32_t selected() const { return sel_; }
    const char* toastText() const { return toastUntil_ ? toast_ : ""; }  // what the note on screen says

private:
    bool passes(const Aircraft& a) const;
    bool onScreen(const Aircraft& a, const View& v) const;
    int collect(bool onlyVisible, uint16_t* out) const;
    const Aircraft* current() const;
    void select(uint32_t hex);
    void cycle(int dir);
    void changed(bool viewMoved);
    void toast(const char* text, uint32_t nowMs);
    void menuAction();
    void lookForAlerts(uint32_t nowMs);
    bool alertOnce(uint32_t hex, uint32_t nowMs);
    // Where the route alerts look from: the phone when it is connected, the map
    // follows it and it has said where it is; otherwise the middle of the map.
    LatLon alertHere() const;
    void lookForRouteAlerts(uint32_t nowMs);
    static void askAlertRoute(void* ctx, const char* callsign);
    void drawRouteAlert(Canvas& fb);

    void drawMap(Canvas& fb, const Status& st);
    void drawDetail(Canvas& fb);
    void drawAircraft(Canvas& fb);
    void drawRoute(Canvas& fb, const Status& st);
    // The pages about the selected aircraft: its flight, its route when the
    // two airports are known, the aircraft itself when the card has the
    // tables. The side keys turn them; another aircraft is chosen on the map.
    static constexpr int kAircraftPagesMax = 3;
    const Route* routeOfSelected() const;
    int aircraftPages(Screen* pages) const;
    void turnPage(int dir);
    void pageHints(Canvas& fb) const;
    bool onAircraftPage() const {
        return screen_ == Screen::Detail || screen_ == Screen::Route || screen_ == Screen::Aircraft;
    }
    void drawMenu(Canvas& fb, const Status& st);
    void drawInfo(Canvas& fb, const Status& st);
    void drawCard(Canvas& fb, const Status& st);
    void drawToast(Canvas& fb);
    void drawPairing(Canvas& fb, const Status& st);
    void drawUpdating(Canvas& fb, const Status& st);
    void drawStatusBar(Canvas& fb, const Status& st);
    void drawBanner(Canvas& fb, const Status& st);
    MapStyle mapStyle() const;
    void refreshBackground();

    Settings& s_;
    Traffic& traffic_;
    RouteCache& routes_;
    Basemap* map_;
    Host& host_;
    const AircraftInfo* info_ = nullptr;
    bool knowsAircraft() const { return info_ && info_->ok(); }

    Screen screen_ = Screen::Map;
    uint32_t sel_ = 0;
    // The menu is a list that depends on what is there (a firmware to install).
    enum class MenuItem : uint8_t {
        Place, Move, SavePlace, Look, Brightness, DimAfter, SleepAfter, OffAfter, Units, DataEvery, Sound, Phone, Language,
        Info, Card, Update, PowerOff
    };
    // What the map shows: one thing at a time in a strip under the map itself,
    // so that a change is seen as it is made.
    // The last one is there only with a relief to show.
    enum class LookItem : uint8_t { Filter, Trails, Runways, Relief, Count };
    uint8_t lookCount() const;
    void lookAction();
    uint8_t lookIndex_ = 0;
    static constexpr int kMenuMax = int(MenuItem::PowerOff) + 1;  // each item at most once
    int menuItems(MenuItem* out) const;
    // The card screen: what can be done with the card as it is.
    enum class CardDo : uint8_t { Eject, Mount, Format, GetData };
    static constexpr int kCardDoMax = 3;  // choices shown at once
    int cardActions(CardDo* out) const;
    void cardAction();
    bool formatArmed() const;
    int cardRow_ = 0;
    int32_t cardMb_ = -1;          // as the platform said at the latest frame
    bool canDownload_ = false;     // ... and Wi-Fi is there, with nothing else coming to the card
    DataNews dataNews_ = DataNews::Unknown;  // what the list of files says, at the latest frame
    bool checkData_ = false;       // the card screen was opened: the list is to be read, once Wi-Fi and the card allow
    uint32_t dataAskedMs_ = 0;     // when it was last asked for
    uint8_t dataDownloadsSeen_ = 0;  // the downloads whose ending was already said
    int8_t dataOutcome_ = 0;       // how the latest one went, 1 or -1: a failure stays written on the card screen until it is left
    uint32_t formatArmedMs_ = 0;   // the first OK on "format": a second one soon after erases the card
    int menuIndex_ = 0;
    int menuTop_ = 0;              // first row shown
    bool updateWaiting_ = false;
    char updateVersion_[12] = {};
    bool asleep_ = false;
    bool dimmed_ = false;  // the light is lowered: nobody has touched a key for a while
    bool phoneConnected_ = false;
    int mapTop_ = theme::kBarH;    // the first row of the map in sight: under the no-connection line, when it is there
    bool updating_ = false;        // a firmware is being installed: the screen says so and the keys wait
    bool havePhonePos_ = false;
    LatLon phonePos_;

    // Moving the map with the keys. An arrow from the middle shows where OK
    // takes it; the side keys turn the arrow. The view stays where it was
    // taken until a place is chosen again, here or in the app.
    void startMove();
    void endMove();
    void moveStep();
    void moveOffset(int& dx, int& dy) const;  // from the middle to where OK takes it, in pixels
    bool samePlace() const;  // still the place (or the phone) the map was moved away from
    void savePlace();
    void nameOfCenter(char* out, size_t cap);
    void settle();
    uint8_t heading_ = 0;         // where the arrow points: eighths of a turn clockwise from north
    bool moved_ = false;
    LatLon movedTo_;
    uint8_t movedFrom_ = 0;       // settings.activePlace when the map was moved
    LatLon movedFromPos_;         // and where that place was
    uint32_t settleAtMs_ = 0;     // the view stopped moving: ask for its aircraft then (0: nothing waits)
    uint32_t lastKeyMs_ = 0;
    // A route alert woke the display then: Sleep and the dimming count from
    // the later of this and the last key; Auto off only from the last key.
    uint32_t alertWokeMs_ = 0;
    uint32_t awakeSinceMs() const {
        return alertWokeMs_ && int32_t(alertWokeMs_ - lastKeyMs_) > 0 ? alertWokeMs_ : lastKeyMs_;
    }
    uint32_t offAskedForMs_ = 0;  // the lastKeyMs_ for which the host was asked to switch off: once for each
    uint32_t nowMs_ = 0;           // time of the latest key or frame
    uint32_t lastRouteAskMs_ = 0;  // limits how often a missing route is asked again
    uint32_t toastUntil_ = 0;
    char toast_[24] = {};
    // Aircraft already announced, so that each is announced once per passage.
    static constexpr int kAlertMemory = 12;
    uint32_t alertedHex_[kAlertMemory] = {};
    uint32_t alertedAtMs_[kAlertMemory] = {};
    uint32_t alertGeneration_ = 0;  // the snapshot already looked at
    const RouteAlerts* alerts_ = nullptr;
    RouteAlertWatch routeWatch_;
    uint32_t routeAlertGeneration_ = 0;  // the snapshot the route alerts already looked at
    bool pairing_ = false;               // the pairing code fills the screen (as at the latest frame)

    std::unique_ptr<Color[]> bgPixels_;
    Canvas bg_;
    bool bgValid_ = false;
    LatLon bgCenter_;
    int bgZoom_ = -1;
    Runways bgRunways_ = Runways::Off;
    uint8_t bgRelief_ = 0;  // how the land of the background is shaded: 0 not, else a ReliefStyle
    Language bgLanguage_ = Language::English;  // of the place names in the background
    std::unique_ptr<PlaneSprites> sprites_;       // normal size
    std::unique_ptr<PlaneSprites> spritesSmall_;  // for crowded views
};

}  // namespace pr
