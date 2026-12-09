// Interface state and key handling. Drawing lives in ui_screens.cpp.
#include "pr/ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "pr/sprites.h"
#include "pr/strings.h"
#include "pr/theme.h"

namespace pr {

namespace {
constexpr int kMenuRows = 6;   // rows of the menu on screen at once
constexpr uint32_t kFormatConfirmMs = 5000;  // how long "format" waits for the second OK
constexpr uint32_t kDataAskAgainMs = 5000;   // the list of files is not asked for more often, with the card screen open
constexpr uint8_t kRefreshSteps[] = {5, 8, 15, 30};
constexpr uint8_t kVolumeSteps[] = {0, 30, 60, 100};

// The value after `now` in a list of steps, going round.
template <typename T, size_t N>
T nextStep(const T (&steps)[N], T now) {
    for (T step : steps) {
        if (step > now) return step;
    }
    return steps[0];
}
constexpr uint32_t kRouteTimeoutMs = 15000;  // an unanswered route request is dropped after this
constexpr uint32_t kRouteRetryMs = 5000;     // and a missing route is asked again at most this often
constexpr uint8_t kBrightnessSteps[] = {30, 70, 100};
// Moving the map: a quarter of the screen a press; the aircraft of the new view
// are asked for once the keys have rested this long, not at every step.
// A step of the map: a quarter of the screen, and as far along a diagonal.
constexpr int kMoveStepPx = kScreenW / 4;
constexpr int kMoveDiagonalPx = 23;  // on each axis: 32 / sqrt(2)
constexpr uint32_t kSettleMs = 1000;
}  // namespace

Ui::Ui(Settings& settings, Traffic& traffic, RouteCache& routes, Basemap* map, Host& host)
    : s_(settings),
      traffic_(traffic),
      routes_(routes),
      map_(map),
      host_(host),
      bgPixels_(new Color[kScreenW * kScreenH]),
      bg_(bgPixels_.get(), kScreenW, kScreenH),
      sprites_(new PlaneSprites(4.8f)),
      spritesSmall_(new PlaneSprites(3.3f)) {}

Ui::~Ui() = default;

// ---------------------------------------------------------------- view ------

bool Ui::followingPhone() const {
    return s_.activePlace == Settings::kFollowPhone;
}

LatLon Ui::here() const {
    if (followingPhone()) return havePhonePos_ ? phonePos_ : s_.places[0].pos;
    return s_.places[std::min<int>(s_.activePlace, s_.placeCount - 1)].pos;
}

LatLon Ui::center() const {
    return moved_ ? movedTo_ : here();
}

View Ui::view() const {
    View v;
    v.center = center();
    v.widthKm = zoomWidthKm(s_.zoom);
    v.screenW = kScreenW;
    v.cx = kScreenW / 2;
    v.cy = theme::kMapCy;
    return v;
}

float Ui::queryRadiusKm() const {
    if (routeAlertsWatchAsleep()) return float(RouteAlertWatch::kRadiusAsleepKm);
    const float kmPerPx = zoomWidthKm(s_.zoom) / float(kScreenW);
    const float halfW = kScreenW / 2.0f * kmPerPx;
    const float halfH = (kScreenH - theme::kMapCy) * kmPerPx;
    const float screen = std::sqrt(halfW * halfW + halfH * halfH) * 1.05f;
    // The route alerts look 10 km around the user, at any zoom and wherever the map is.
    if (alerts_ && alerts_->active()) {
        const float alerts = float(distanceKm(center(), alertHere()) + RouteAlertWatch::kRadiusKm);
        if (alerts > screen) return alerts;
    }
    return screen;
}

void Ui::setPhoneLocation(const LatLon& p) {
    const LatLon before = center();
    const bool first = !havePhonePos_;
    phonePos_ = p;
    havePhonePos_ = true;
    // A view that follows the phone asks for its aircraft at the first
    // position, and again once it has moved a couple of pixels (the map itself
    // follows from half a pixel).
    if (followingPhone() && !moved_ && (first || distanceKm(before, p) > zoomWidthKm(s_.zoom) / 64.0)) {
        host_.viewChanged();
    }
}

void Ui::clearPhoneLocation() {
    havePhonePos_ = false;
}

uint8_t Ui::backlightNow() const {
    if (asleep_) return 0;
    if (!dimmed_) return s_.brightness;
    // Half as bright to the eye: with the squared curve of the light it is a
    // quarter of the current, and still easy to read indoors.
    const int low = s_.brightness / 2;
    return uint8_t(low < 5 ? 5 : low);
}

void Ui::invalidate() {
    s_.sanitize();
    bgValid_ = false;
    if (moved_ && !samePlace()) moved_ = false;  // a place chosen from outside: the map goes to it
}

// ----------------------------------------------------------- selection ------

bool Ui::passes(const Aircraft& a) const {
    switch (s_.filter) {
        case Filter::Airborne: return !a.onGround;
        case Filter::High: return !a.onGround && a.altFt >= 20000;
        case Filter::Low: return a.onGround || a.altFt < 10000;
        default: return true;
    }
}

bool Ui::onScreen(const Aircraft& a, const View& v) const {
    float x, y;
    v.toScreen(a.pos, x, y);
    return x > 4 && x < kScreenW - 4 && y > mapTop_ + 4 && y < kScreenH - theme::kStripH - 2;
}

// Fills `out` with indices into the traffic store, nearest to the centre first.
int Ui::collect(bool onlyVisible, uint16_t* out) const {
    static float dist[Traffic::kMax];  // the interface runs on a single task
    const View v = view();
    int n = 0;
    for (int i = 0; i < traffic_.count(); ++i) {
        const Aircraft& a = traffic_.at(i);
        if (!passes(a)) continue;
        if (onlyVisible && !onScreen(a, v)) continue;
        dist[i] = float(distanceKm(v.center, a.pos));
        out[n++] = uint16_t(i);
    }
    std::sort(out, out + n, [](uint16_t a, uint16_t b) { return dist[a] < dist[b]; });
    return n;
}

const Aircraft* Ui::current() const {
    return sel_ ? traffic_.find(sel_) : nullptr;
}

void Ui::select(uint32_t hex) {
    sel_ = hex;
    const Aircraft* a = current();
    if (a && a->callsign[0] && routes_.markPending(a->callsign, nowMs_)) {
        lastRouteAskMs_ = nowMs_;
        host_.requestRoute(a->callsign);
    }
}

void Ui::cycle(int dir) {
    uint16_t idx[Traffic::kMax];
    const int n = collect(true, idx);
    if (n == 0) return;
    int pos = 0;
    for (int i = 0; i < n; ++i) {
        if (traffic_.at(idx[i]).hex == sel_) {
            pos = i;
            break;
        }
    }
    pos = (pos + dir + n) % n;
    select(traffic_.at(idx[pos]).hex);
}

// A route to have a page about: known, with its two airports, and one this
// aircraft can be flying.
const Route* Ui::routeOfSelected() const {
    const Aircraft* a = current();
    const Route* r = a ? routes_.find(a->callsign) : nullptr;
    return r && r->state == Route::State::Known && r->hasAirports && r->fits(a->pos) ? r : nullptr;
}

int Ui::aircraftPages(Screen* pages) const {
    int n = 0;
    pages[n++] = Screen::Detail;
    if (routeOfSelected()) pages[n++] = Screen::Route;
    if (knowsAircraft()) pages[n++] = Screen::Aircraft;
    return n;
}

void Ui::turnPage(int dir) {
    Screen pages[kAircraftPagesMax];
    const int n = aircraftPages(pages);
    int at = 0;
    for (int i = 0; i < n; ++i) {
        if (pages[i] == screen_) at = i;
    }
    screen_ = pages[(at + dir + n) % n];
}

// ----------------------------------------------------------------- keys ------

void Ui::changed(bool viewMoved) {
    s_.sanitize();
    if (viewMoved) bgValid_ = false;
    host_.settingsChanged();
    if (viewMoved) host_.viewChanged();
}

// ---------------------------------------------------------------- alerts ------

// True the first time an aircraft is seen (again after a quarter of an hour).
bool Ui::alertOnce(uint32_t hex, uint32_t nowMs) {
    constexpr uint32_t kAgainAfterMs = 15 * 60 * 1000;
    int slot = -1;
    for (int i = 0; i < kAlertMemory && slot < 0; ++i) {
        if (alertedHex_[i] != hex) continue;
        if (uint32_t(nowMs - alertedAtMs_[i]) < kAgainAfterMs) return false;
        slot = i;
    }
    if (slot < 0) {  // new: a free place, or the oldest
        slot = 0;
        for (int i = 0; i < kAlertMemory; ++i) {
            if (alertedHex_[i] == 0) {
                slot = i;
                break;
            }
            if (uint32_t(nowMs - alertedAtMs_[i]) > uint32_t(nowMs - alertedAtMs_[slot])) slot = i;
        }
    }
    alertedHex_[slot] = hex;
    alertedAtMs_[slot] = nowMs;
    return true;
}

// Once per snapshot: an aircraft declaring an emergency anywhere in the picture,
// or one passing close to where we are. One announcement at a time; the
// emergency comes first.
void Ui::lookForAlerts(uint32_t nowMs) {
    if (traffic_.generation() == alertGeneration_) return;
    alertGeneration_ = traffic_.generation();
    if (!s_.alertOverhead && !s_.alertEmergency) return;
    constexpr double kCloseKm = 5.0;
    const LatLon me = here();
    const Aircraft* found = nullptr;
    Alert kind = Alert::Overhead;
    for (int i = 0; i < traffic_.count(); ++i) {
        const Aircraft& a = traffic_.at(i);
        if (s_.alertEmergency && a.emergency && alertOnce(a.hex ^ 0x80000000u, nowMs)) {
            found = &a;
            kind = Alert::Emergency;
            break;
        }
        if (s_.alertOverhead && !found && !a.onGround && passes(a) && distanceKm(me, a.pos) <= kCloseKm &&
            alertOnce(a.hex, nowMs)) {
            found = &a;
        }
    }
    if (!found) return;
    char buf[12], text[24];
    const char* name = found->label(buf, sizeof buf);  // the callsign itself, or `buf` filled with a fallback
    if (kind == Alert::Emergency) {
        std::snprintf(text, sizeof text, "%s %s", name, tr(Str::Emergency));
        if (asleep_ || dimmed_) {  // worth waking the display for, and the full light
            asleep_ = dimmed_ = false;
            lastKeyMs_ = nowMs;
            host_.setBacklight(s_.brightness);
        }
    } else {
        std::snprintf(text, sizeof text, "%s %s", name, tr(Str::Overhead));
    }
    toast(text, nowMs);
    toastUntil_ = nowMs + (kind == Alert::Emergency ? 6000 : 3000);
    host_.alert(kind);
}

// ---------------------------------------------------------- route alerts ------

LatLon Ui::queryCenter() const {
    return routeAlertsWatchAsleep() ? alertHere() : center();
}

LatLon Ui::alertHere() const {
    return phoneConnected_ && followingPhone() && havePhonePos_ ? phonePos_ : center();
}

void Ui::askAlertRoute(void* ctx, const char* callsign) {
    static_cast<Ui*>(ctx)->host_.requestAlertRoute(callsign);
}

// Once per snapshot, like the other alerts. A new note lights the display up,
// asleep too: it stays until a key closes it, and if the display goes back to
// sleep first (its Sleep timer starts again now; Auto off does not) it is there
// at the next look.
void Ui::lookForRouteAlerts(uint32_t nowMs) {
    if (traffic_.generation() == routeAlertGeneration_) return;
    routeAlertGeneration_ = traffic_.generation();
    if (!alerts_) return;
    if (!alerts_->enabled) routeWatch_.clearNotes();  // switched off: what was waiting goes too
    const double radiusKm = asleep_ ? RouteAlertWatch::kRadiusAsleepKm : RouteAlertWatch::kRadiusKm;
    if (!routeWatch_.look(*alerts_, traffic_, routes_, alertHere(), radiusKm, nowMs, askAlertRoute, this)) return;
    if (asleep_ || dimmed_) {
        asleep_ = dimmed_ = false;
        alertWokeMs_ = nowMs ? nowMs : 1;  // not a key: Auto off keeps counting from the last one
        host_.setBacklight(s_.brightness);
    }
}

void Ui::toast(const char* text, uint32_t nowMs) {
    std::snprintf(toast_, sizeof toast_, "%s", text);
    toastUntil_ = nowMs + 1600;
}

int Ui::menuItems(MenuItem* out) const {
    int n = 0;
    // The place first: OK held and then OK goes to the next one, or back to
    // it when the map was moved (which the two side keys do from the map).
    out[n++] = MenuItem::Place;
    out[n++] = MenuItem::Move;
    if (moved_) out[n++] = MenuItem::SavePlace;
    out[n++] = MenuItem::Look;
    out[n++] = MenuItem::Brightness;
    out[n++] = MenuItem::DimAfter;
    out[n++] = MenuItem::SleepAfter;
    out[n++] = MenuItem::OffAfter;
    out[n++] = MenuItem::Units;
    out[n++] = MenuItem::DataEvery;
    out[n++] = MenuItem::Sound;
    out[n++] = MenuItem::Phone;
    out[n++] = MenuItem::Language;
    out[n++] = MenuItem::Info;
    out[n++] = MenuItem::Card;
    if (updateWaiting_) out[n++] = MenuItem::Update;
    out[n++] = MenuItem::PowerOff;
    return n;
}

void Ui::menuAction() {
    MenuItem items[kMenuMax];
    const int count = menuItems(items);
    if (menuIndex_ >= count) menuIndex_ = count - 1;
    switch (items[menuIndex_]) {
        case MenuItem::Place:
            // Back to the place the map was moved away from; then the saved
            // places, then "follow phone" when a phone is there.
            if (moved_) moved_ = false;
            else if (followingPhone()) s_.activePlace = 0;
            else if (s_.activePlace + 1 < s_.placeCount) ++s_.activePlace;
            else s_.activePlace = phoneConnected_ ? Settings::kFollowPhone : 0;
            settleAtMs_ = 0;  // asked for below
            sel_ = 0;
            changed(true);
            break;
        case MenuItem::Move:
            startMove();
            break;
        case MenuItem::SavePlace:
            savePlace();
            break;
        case MenuItem::Brightness:
            s_.brightness = nextStep(kBrightnessSteps, s_.brightness);
            host_.setBacklight(s_.brightness);
            changed(false);
            break;
        case MenuItem::Look:
            screen_ = Screen::Look;
            lookIndex_ = 0;  // from the first, every time, as the menu does
            break;
        case MenuItem::DimAfter:
            // Only the times before the display rests (or the device switches
            // off), then "never": a longer one would be shortened at once, and
            // the row would never go round.
            s_.dimAfterSec = nextStep(kDimSteps, s_.dimAfterSec);
            if (s_.dimLimitSec() && s_.dimAfterSec >= s_.dimLimitSec()) s_.dimAfterSec = 0;
            changed(false);
            break;
        case MenuItem::SleepAfter:  // the same, before the device switches off
            s_.screenTimeoutSec = nextStep(kSleepSteps, s_.screenTimeoutSec);
            if (s_.offAfterSec && s_.screenTimeoutSec >= s_.offAfterSec) s_.screenTimeoutSec = 0;
            changed(false);  // which shortens the time of the light, if it would no longer come first
            break;
        case MenuItem::OffAfter:
            s_.offAfterSec = nextStep(kOffSteps, s_.offAfterSec);
            changed(false);  // ... and this one the display's, and the light's
            break;
        case MenuItem::Units:
            s_.units = Units((uint8_t(s_.units) + 1) % uint8_t(Units::Count));
            changed(false);
            break;
        case MenuItem::DataEvery:
            s_.refreshSec = nextStep(kRefreshSteps, s_.refreshSec);
            changed(false);
            break;
        case MenuItem::Sound:
            s_.volume = nextStep(kVolumeSteps, s_.volume);
            changed(false);
            host_.soundPreview();
            break;
        case MenuItem::Phone:
            s_.phoneAlways = !s_.phoneAlways;
            changed(false);
            break;
        case MenuItem::Language:
            s_.language = Language((uint8_t(s_.language) + 1) % uint8_t(Language::Count));
            setLanguage(s_.language);
            changed(false);
            break;
        case MenuItem::Info:
            screen_ = Screen::Info;
            break;
        case MenuItem::Card:
            screen_ = Screen::Card;
            checkData_ = true;  // the list of the files to download is read at the next frame
            cardRow_ = 0;
            formatArmedMs_ = 0;
            break;
        case MenuItem::Update:
            screen_ = Screen::Map;
            host_.installUpdate();
            break;
        case MenuItem::PowerOff:
            screen_ = Screen::Map;
            host_.powerOff();
            break;
    }
}

int Ui::cardActions(CardDo* out) const {
    int n = 0;
    if (cardMb_ >= 0) {
        out[n++] = CardDo::Eject;
        out[n++] = CardDo::Format;
        // Only when the list has something new, or did not come: to try again.
        if (canDownload_ && (dataNews_ == DataNews::New || dataNews_ == DataNews::NoAnswer)) out[n++] = CardDo::GetData;
    } else if (cardMb_ == -3 || cardMb_ == -1) {
        // Ejected on purpose (formatting waits until it is back), or none seen:
        // one may have been put in since, and the slot has no switch to say so.
        out[n++] = CardDo::Mount;
    } else if (cardMb_ == -2) {
        out[n++] = CardDo::Format;
    }
    return n;
}

bool Ui::formatArmed() const {
    return formatArmedMs_ && nowMs_ - formatArmedMs_ < kFormatConfirmMs;
}

void Ui::cardAction() {
    CardDo actions[kCardDoMax];
    const int count = cardActions(actions);
    if (count == 0) return;
    if (cardRow_ >= count) cardRow_ = 0;
    switch (actions[cardRow_]) {
        case CardDo::Eject: host_.cardEject(); break;
        case CardDo::Mount:
            toast(tr(Str::CardLooking), nowMs_);  // with no card nothing else would change
            host_.cardMount();
            break;
        case CardDo::Format:
            if (!formatArmed()) {  // the first OK only asks: everything on the card is about to go
                formatArmedMs_ = nowMs_ ? nowMs_ : 1;
                return;
            }
            formatArmedMs_ = 0;
            toast(tr(Str::CardFormatting), nowMs_);  // the frame before the formatting, which holds the screen
            host_.cardFormat();
            break;
        case CardDo::GetData:
            dataOutcome_ = 0;                     // the progress takes the place of how the one before went
            toast(tr(Str::CardGetting), nowMs_);  // until the first pieces arrive nothing else would change
            host_.cardGetData();
            break;
    }
    cardRow_ = 0;  // the choices change with the card
}

void Ui::lookAction() {
    switch (LookItem(lookIndex_)) {
        case LookItem::Filter: s_.filter = Filter((uint8_t(s_.filter) + 1) % uint8_t(Filter::Count)); break;
        case LookItem::Trails: s_.trails = Trails((uint8_t(s_.trails) + 1) % uint8_t(Trails::Count)); break;
        case LookItem::Runways: s_.runways = Runways((uint8_t(s_.runways) + 1) % uint8_t(Runways::Count)); break;
        case LookItem::Relief: s_.relief = ReliefStyle((uint8_t(s_.relief) + 1) % uint8_t(ReliefStyle::Count)); break;
        case LookItem::Count: break;
    }
    changed(false);
}

uint8_t Ui::lookCount() const {
    return uint8_t(uint8_t(LookItem::Count) - (map_ && map_->hasRelief() ? 0 : 1));
}

void Ui::key(Key k, uint32_t nowMs) {
    nowMs_ = nowMs;
    lastKeyMs_ = nowMs;
    setLanguage(s_.language);  // a key may leave a note
    if (asleep_) {  // the first press only wakes the display
        asleep_ = dimmed_ = false;
        host_.setBacklight(s_.brightness);
        return;
    }
    if (dimmed_) {  // the light comes back, and the key does its job
        dimmed_ = false;
        host_.setBacklight(s_.brightness);
    }
    if (updating_) return;  // nothing to do but wait
    if (routeAlertOnScreen()) {  // the press only closes the note; the next one waiting comes
        routeWatch_.dismiss();
        return;
    }
    if (k == Key::Sides) {  // both side keys: into moving the map from the map, and out of it
        if (screen_ == Screen::Map) startMove();
        else if (screen_ == Screen::Move) endMove();
        return;
    }
    switch (screen_) {
        case Screen::Map:
            if (!sel_) {
                if (k == Key::Left && s_.zoom > 0) {
                    --s_.zoom;
                    changed(true);
                } else if (k == Key::Right && s_.zoom < kZoomCount - 1) {
                    ++s_.zoom;
                    changed(true);
                } else if (k == Key::Ok) {
                    uint16_t idx[Traffic::kMax];
                    if (collect(true, idx) > 0) select(traffic_.at(idx[0]).hex);
                    else toast(tr(Str::NoAircraft), nowMs);
                } else if (k == Key::OkLong) {
                    screen_ = Screen::Menu;
                    menuIndex_ = 0;
                    menuTop_ = 0;
                }
            } else {
                if (k == Key::Left) cycle(-1);
                else if (k == Key::Right) cycle(1);
                else if (k == Key::Ok) screen_ = Screen::Detail;
                else sel_ = 0;
            }
            break;
        case Screen::Detail:
        case Screen::Route:
        case Screen::Aircraft:
            if (k == Key::Left) turnPage(-1);
            else if (k == Key::Right) turnPage(1);
            else {
                screen_ = Screen::Map;
                const Aircraft* a = current();
                if (k == Key::OkLong || !a || !onScreen(*a, view())) sel_ = 0;
            }
            break;
        case Screen::Menu: {
            MenuItem items[kMenuMax];
            const int count = menuItems(items);
            if (k == Key::Left) menuIndex_ = (menuIndex_ + count - 1) % count;
            else if (k == Key::Right) menuIndex_ = (menuIndex_ + 1) % count;
            else if (k == Key::Ok) menuAction();
            else screen_ = Screen::Map;
            // Keep the chosen row among the ones on screen.
            if (menuIndex_ < menuTop_) menuTop_ = menuIndex_;
            if (menuIndex_ >= menuTop_ + kMenuRows) menuTop_ = menuIndex_ - kMenuRows + 1;
            break;
        }
        case Screen::Info:
            screen_ = Screen::Menu;
            break;
        case Screen::Look: {
            const uint8_t count = lookCount();
            if (lookIndex_ >= count) lookIndex_ = 0;  // the relief went with its card
            if (k == Key::OkLong) screen_ = Screen::Map;
            else if (k == Key::Ok) lookAction();
            else lookIndex_ = uint8_t((lookIndex_ + (k == Key::Left ? count - 1 : 1)) % count);
            break;
        }
        case Screen::Move:
            if (k == Key::OkLong) endMove();
            else if (k == Key::Ok) moveStep();
            else heading_ = uint8_t((heading_ + (k == Key::Left ? 7 : 1)) % 8);  // the left key turns it left
            break;
        case Screen::Card: {
            CardDo actions[kCardDoMax];
            const int count = cardActions(actions);
            if (k == Key::OkLong) {
                screen_ = Screen::Menu;
                formatArmedMs_ = 0;
                dataOutcome_ = 0;  // how the download went has been read
            } else if (k == Key::Left || k == Key::Right) {
                if (count) cardRow_ = (cardRow_ + (k == Key::Left ? count - 1 : 1)) % count;
                formatArmedMs_ = 0;  // moving away is a "no"
            } else {
                cardAction();
            }
            break;
        }
    }
}

// --------------------------------------------------------------- moving ------

// One press of a side key while moving the map: a quarter of the screen west
// or east, north or south, or a step of zoom (wider on the left, as on the map).
void Ui::startMove() {
    sel_ = 0;
    screen_ = Screen::Move;
    heading_ = 0;  // north, every time: where the arrow starts is not to be remembered
}

void Ui::endMove() {
    screen_ = Screen::Map;
    if (settleAtMs_) settle();  // where it stopped: no need to wait
}

void Ui::moveOffset(int& dx, int& dy) const {
    static const int8_t kX[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    static const int8_t kY[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
    const int step = heading_ % 2 ? kMoveDiagonalPx : kMoveStepPx;
    dx = kX[heading_] * step;
    dy = kY[heading_] * step;
}

// The tip of the arrow becomes the middle of the map.
void Ui::moveStep() {
    int dx, dy;
    moveOffset(dx, dy);
    View v = view();
    LatLon c = v.center;
    c.lon = wrap180(c.lon + dx / v.pxPerDegLon());
    c.lat = std::max(-kMaxLat, std::min(kMaxLat, c.lat - dy / v.pxPerDegLat()));
    if (!moved_) {
        movedFrom_ = s_.activePlace;
        movedFromPos_ = here();
    }
    // Back over the place it started from: not moved any more.
    v.center = c;
    float x, y;
    v.toScreen(here(), x, y);
    moved_ = std::fabs(x - float(v.cx)) >= 0.5f || std::fabs(y - float(v.cy)) >= 0.5f;
    movedTo_ = c;
    settleAtMs_ = nowMs_ + kSettleMs;
    if (!settleAtMs_) settleAtMs_ = 1;  // 0 means that nothing waits
}

bool Ui::samePlace() const {
    if (s_.activePlace != movedFrom_) return false;
    if (followingPhone()) return true;
    const LatLon p = here();  // the place itself may have been changed in the app
    return std::lround(p.lat * 1e5) == std::lround(movedFromPos_.lat * 1e5) &&
           std::lround(p.lon * 1e5) == std::lround(movedFromPos_.lon * 1e5);
}

// The view has rested: its aircraft are asked for.
void Ui::settle() {
    settleAtMs_ = 0;
    host_.viewChanged();
}

// Keeps the middle of the moved map as a new place, and makes it the place:
// the view stays where it is, and the menu's first row shows the name it got.
void Ui::savePlace() {
    static_assert(Settings::kMaxPlaces == 6, "the note says six");
    if (s_.placeCount >= Settings::kMaxPlaces) {
        toast(tr(Str::PlacesFull), nowMs_);
        return;
    }
    const bool wasFollowing = followingPhone();
    Place& p = s_.places[s_.placeCount];
    p = Place();
    nameOfCenter(p.name, sizeof p.name);
    uniquePlaceName(p.name, s_.places, s_.placeCount);  // a second place near the same town: "ROME 2"
    // As the settings keep it: the same place after a trip through the phone.
    p.pos = {std::round(movedTo_.lat * 1e5) / 1e5, std::round(movedTo_.lon * 1e5) / 1e5};
    s_.activePlace = s_.placeCount++;
    moved_ = false;
    menuIndex_ = menuTop_ = 0;
    toast(tr(Str::PlaceSaved), nowMs_);
    changed(false);
    if (wasFollowing) host_.viewChanged();  // the phone stops sending where it is
}

// --------------------------------------------------------------- frame ------

uint32_t Ui::framePeriodMs() const {
    const uint32_t period = [&]() -> uint32_t {
        if (asleep_) return 1000;
        if (toastUntil_ || updating_) return 200;  // the toast has to go away on time, the percentage has to move
        if (screen_ != Screen::Map && screen_ != Screen::Move && screen_ != Screen::Look) return 500;  // lists change with the data only
        // On the map only the aircraft move: the next frame is due when the
        // fastest one in the picture has covered half a pixel. With an empty
        // sky, or a slow one, the processor sleeps longer.
        const View v = view();
        float fastestKt = 0;
        for (int i = 0; i < traffic_.count(); ++i) {
            const Aircraft& a = traffic_.at(i);
            if (a.gsKt > fastestKt && passes(a) && onScreen(a, v)) fastestKt = a.gsKt;
        }
        if (fastestKt < 1) return 1000;
        const float metersPerPx = zoomWidthKm(s_.zoom) * 1000.0f / kScreenW;
        const float ms = 0.5f * metersPerPx / (fastestKt * 0.5144f) * 1000.0f;
        return uint32_t(ms < 200 ? 200 : ms > 1000 ? 1000 : ms);
    }();
    if (!settleAtMs_) return period;
    const int32_t left = int32_t(settleAtMs_ - nowMs_);  // the aircraft of a view that came to rest, on time
    return left <= 0 ? 0 : std::min(period, uint32_t(left));
}

void Ui::render(Canvas& fb, const Status& st, uint32_t nowMs) {
    nowMs_ = nowMs;
    setLanguage(s_.language);  // the settings may have come from the phone
    phoneConnected_ = st.phoneConnected;
    mapTop_ = theme::kBarH + (noLinkNotice(st) ? theme::kNoticeH : 0);
    if (lastKeyMs_ == 0) lastKeyMs_ = nowMs ? nowMs : 1;
    updating_ = st.updatePercent != -1;
    updateWaiting_ = st.updateVersion[0] != 0;
    cardMb_ = st.cardMb;
    canDownload_ = st.link == LinkKind::Wifi && st.cardIncomingPct < 0;
    dataNews_ = st.dataNews;
    // A download ended: a note says how it went, wherever one is, and the card
    // screen keeps saying it. Counted, not compared: two failures in a row, the
    // second at once, are two endings to tell.
    if (st.dataDownloadsEnded != dataDownloadsSeen_) {
        dataDownloadsSeen_ = st.dataDownloadsEnded;
        dataOutcome_ = st.dataDownloadOk ? 1 : -1;
        toast(tr(st.dataDownloadOk ? Str::DataUpdated : Str::DownloadFailed), nowMs);
    }
    // The list of the files to download is read when the card screen is opened,
    // or as soon as there are a card and Wi-Fi with it open; and again, not too
    // often, when what it said no longer holds (the card changed).
    if (screen_ == Screen::Card && cardMb_ >= 0 && canDownload_ &&
        (checkData_ || (st.dataNews == DataNews::Unknown && nowMs - dataAskedMs_ >= kDataAskAgainMs))) {
        checkData_ = false;
        dataAskedMs_ = nowMs;
        host_.cardCheckData();
    }
    std::snprintf(updateVersion_, sizeof updateVersion_, "%s", st.updateVersion);
    if ((asleep_ || dimmed_) && (st.passkey || updating_)) {  // pairing must be visible, and so must an installation
        asleep_ = dimmed_ = false;
        lastKeyMs_ = nowMs;
        host_.setBacklight(s_.brightness);
    }
    lookForAlerts(nowMs);  // also with the display dark: the sound still tells
    pairing_ = st.passkey != 0;
    lookForRouteAlerts(nowMs);
    if (settleAtMs_ && int32_t(nowMs - settleAtMs_) >= 0) settle();
    // Left on with nobody at the keys: off, as with the key held, to spare the
    // battery. Not in the middle of what would be lost: a firmware being
    // installed, a file coming to the card, a pairing code being read.
    // Asked once for each wait: the light and the display stay as they are in
    // the meantime, with no flash before the dark.
    if (s_.offAfterSec && offAskedForMs_ != lastKeyMs_ && nowMs - lastKeyMs_ > uint32_t(s_.offAfterSec) * 1000u &&
        !updating_ && !st.passkey && st.cardIncomingPct < 0) {
        offAskedForMs_ = lastKeyMs_;
        host_.powerOff();
    }
    if (!asleep_ && s_.screenTimeoutSec && nowMs - awakeSinceMs() > uint32_t(s_.screenTimeoutSec) * 1000u) {
        asleep_ = true;
        dimmed_ = false;
        host_.setBacklight(0);
    }
    if (asleep_) return;
    // The light is what draws most: lowered when nobody has touched a key for a while.
    const bool idle = s_.dimAfterSec && nowMs - awakeSinceMs() > uint32_t(s_.dimAfterSec) * 1000u && !st.passkey && !updating_;
    if (idle != dimmed_) {
        dimmed_ = idle;
        host_.setBacklight(backlightNow());
    }

    if (sel_) {
        const Aircraft* a = current();
        if (!a || !passes(*a)) {
            sel_ = 0;
            if (onAircraftPage()) screen_ = Screen::Map;
        } else if (screen_ == Screen::Map && !onScreen(*a, view())) {
            sel_ = 0;
        }
    } else if (onAircraftPage()) {
        screen_ = Screen::Map;
    }
    if (screen_ == Screen::Route && !routeOfSelected()) screen_ = Screen::Detail;  // the route went, and its page with it
    if (toastUntil_ && int32_t(nowMs - toastUntil_) > 0) toastUntil_ = 0;

    // A route request can get lost (no link at that moment, a busy queue): give
    // up waiting after a while and ask again while the flight is still selected.
    routes_.expirePending(nowMs, kRouteTimeoutMs);
    if (const Aircraft* a = current()) {
        if (a->callsign[0] && !routes_.find(a->callsign) && uint32_t(nowMs - lastRouteAskMs_) > kRouteRetryMs &&
            routes_.markPending(a->callsign, nowMs)) {
            lastRouteAskMs_ = nowMs;
            host_.requestRoute(a->callsign);
        }
    }

    fb.resetClip();
    if (updating_) {
        drawUpdating(fb, st);
    } else if (st.passkey) {
        drawPairing(fb, st);
    } else {
        switch (screen_) {
            case Screen::Map:
            case Screen::Move:
            case Screen::Look: drawMap(fb, st); break;
            case Screen::Detail: drawDetail(fb); break;
            case Screen::Aircraft: drawAircraft(fb); break;
            case Screen::Route: drawRoute(fb, st); break;
            case Screen::Menu: drawMenu(fb, st); break;
            case Screen::Info: drawInfo(fb, st); break;
            case Screen::Card: drawCard(fb, st); break;
        }
        fb.resetClip();
        if (toastUntil_ && int32_t(nowMs - toastUntil_) <= 0) drawToast(fb);
        fb.resetClip();
        if (routeAlertOnScreen()) drawRouteAlert(fb);
    }
    fb.resetClip();
    drawStatusBar(fb, st);
}

}  // namespace pr
