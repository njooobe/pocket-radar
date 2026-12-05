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
constexpr int kMenuItems = 5;  // place, screen, filter, info, power off
constexpr uint32_t kRouteTimeoutMs = 15000;  // an unanswered route request is dropped after this
constexpr uint32_t kRouteRetryMs = 5000;     // and a missing route is asked again at most this often
constexpr uint8_t kBrightnessSteps[] = {30, 70, 100};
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

LatLon Ui::center() const {
    if (followingPhone()) return havePhonePos_ ? phonePos_ : s_.places[0].pos;
    return s_.places[std::min<int>(s_.activePlace, s_.placeCount - 1)].pos;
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
    const float kmPerPx = zoomWidthKm(s_.zoom) / float(kScreenW);
    const float halfW = kScreenW / 2.0f * kmPerPx;
    const float halfH = (kScreenH - theme::kMapCy) * kmPerPx;
    return std::sqrt(halfW * halfW + halfH * halfH) * 1.05f;
}

void Ui::setPhoneLocation(const LatLon& p) {
    phonePos_ = p;
    const bool first = !havePhonePos_;
    havePhonePos_ = true;
    if (followingPhone() && first) host_.viewChanged();
}

void Ui::clearPhoneLocation() {
    havePhonePos_ = false;
}

void Ui::invalidate() {
    s_.sanitize();
    bgValid_ = false;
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
    return x > 4 && x < kScreenW - 4 && y > theme::kBarH + 4 && y < kScreenH - theme::kStripH - 2;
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

void Ui::cycle(int dir, bool onlyVisible) {
    uint16_t idx[Traffic::kMax];
    const int n = collect(onlyVisible, idx);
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

// ----------------------------------------------------------------- keys ------

void Ui::changed(bool viewMoved) {
    s_.sanitize();
    if (viewMoved) bgValid_ = false;
    host_.settingsChanged();
    if (viewMoved) host_.viewChanged();
}

void Ui::toast(const char* text, uint32_t nowMs) {
    std::snprintf(toast_, sizeof toast_, "%s", text);
    toastUntil_ = nowMs + 1600;
}

void Ui::menuAction() {
    switch (menuIndex_) {
        case 0:  // place: saved places first, then "follow phone" when a phone is there
            if (followingPhone()) s_.activePlace = 0;
            else if (s_.activePlace + 1 < s_.placeCount) ++s_.activePlace;
            else s_.activePlace = phoneConnected_ ? Settings::kFollowPhone : 0;
            sel_ = 0;
            changed(true);
            break;
        case 1: {  // brightness
            uint8_t next = kBrightnessSteps[0];
            for (uint8_t step : kBrightnessSteps) {
                if (step > s_.brightness) {
                    next = step;
                    break;
                }
            }
            s_.brightness = next;
            host_.setBacklight(s_.brightness);
            changed(false);
            break;
        }
        case 2:
            s_.filter = Filter((uint8_t(s_.filter) + 1) % uint8_t(Filter::Count));
            changed(false);
            break;
        case 3:
            screen_ = Screen::Info;
            break;
        default:
            screen_ = Screen::Map;
            host_.powerOff();
            break;
    }
}

void Ui::key(Key k, uint32_t nowMs) {
    nowMs_ = nowMs;
    lastKeyMs_ = nowMs;
    if (asleep_) {  // the first press only wakes the display
        asleep_ = false;
        host_.setBacklight(s_.brightness);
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
                }
            } else {
                if (k == Key::Left) cycle(-1, true);
                else if (k == Key::Right) cycle(1, true);
                else if (k == Key::Ok) screen_ = Screen::Detail;
                else sel_ = 0;
            }
            break;
        case Screen::Detail:
            if (k == Key::Left) cycle(-1, false);
            else if (k == Key::Right) cycle(1, false);
            else {
                screen_ = Screen::Map;
                const Aircraft* a = current();
                if (k == Key::OkLong || !a || !onScreen(*a, view())) sel_ = 0;
            }
            break;
        case Screen::Menu:
            if (k == Key::Left) menuIndex_ = (menuIndex_ + kMenuItems - 1) % kMenuItems;
            else if (k == Key::Right) menuIndex_ = (menuIndex_ + 1) % kMenuItems;
            else if (k == Key::Ok) menuAction();
            else screen_ = Screen::Map;
            break;
        case Screen::Info:
            screen_ = Screen::Menu;
            break;
    }
}

// --------------------------------------------------------------- frame ------

void Ui::render(Canvas& fb, const Status& st, uint32_t nowMs) {
    nowMs_ = nowMs;
    phoneConnected_ = st.phoneConnected;
    if (lastKeyMs_ == 0) lastKeyMs_ = nowMs ? nowMs : 1;
    if (asleep_ && st.passkey) {  // pairing must be visible
        asleep_ = false;
        lastKeyMs_ = nowMs;
        host_.setBacklight(s_.brightness);
    }
    if (!asleep_ && s_.screenTimeoutSec && nowMs - lastKeyMs_ > uint32_t(s_.screenTimeoutSec) * 1000u) {
        asleep_ = true;
        host_.setBacklight(0);
    }
    if (asleep_) return;

    if (sel_) {
        const Aircraft* a = current();
        if (!a || !passes(*a)) {
            sel_ = 0;
            if (screen_ == Screen::Detail) screen_ = Screen::Map;
        } else if (screen_ == Screen::Map && !onScreen(*a, view())) {
            sel_ = 0;
        }
    } else if (screen_ == Screen::Detail) {
        screen_ = Screen::Map;
    }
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
    if (st.passkey) {
        drawPairing(fb, st);
    } else {
        switch (screen_) {
            case Screen::Map: drawMap(fb, st, nowMs); break;
            case Screen::Detail: drawDetail(fb); break;
            case Screen::Menu: drawMenu(fb, st); break;
            case Screen::Info: drawInfo(fb, st); break;
        }
    }
    fb.resetClip();
    drawStatusBar(fb, st);
}

}  // namespace pr
