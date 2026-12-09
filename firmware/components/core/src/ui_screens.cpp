// Drawing of every screen. Layout follows the mockup in docs/progetto.html.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "pr/format.h"
#include "pr/icons.h"
#include "pr/sprites.h"
#include "pr/strings.h"
#include "pr/theme.h"
#include "pr/ui.h"

namespace pr {

using namespace theme;

namespace {

constexpr int W = kScreenW, H = kScreenH;

// Cities and airports get denser as the view gets closer. Cities down to rank
// 7 even from far away: the ranks are uneven (Turin is 6, Bologna 7), and at
// most six names are written, the most important first.
const int kPlaceRank[kZoomCount] = {7, 7, 7, 7, 8, 10, 10, 10};
const int kAirportRank[kZoomCount] = {2, 3, 4, 6, 9, 10, 10, 10};
// Only the detailed map (the one on the SD card) has these, and only in its
// closest level: 0 motorways, 1 main roads too, 2 every road, -1 none.
const int kRoadRank[kZoomCount] = {-1, -1, -1, 0, 1, 2, 2, 2};
const bool kRail[kZoomCount] = {false, false, false, false, true, true, true, true};
// Runways, from the view in which a long one is a couple of pixels: the long
// ones (0), the medium ones too (1), all of them (2); -1 none.
const int kRunwaySize[kZoomCount] = {-1, -1, 0, 1, 2, 2, 2, 2};
const int kRunwayWidth[kZoomCount] = {1, 1, 1, 1, 1, 2, 0, 0};  // 0: as wide as the runway is
// The rest of an airport's ground, which only the detailed map has: the aprons
// from the view in which they are more than a dot, the taxiways and the
// terminals from the one in which they can be told apart.
constexpr int kApronsFromZoom = 6, kTaxiwaysFromZoom = 7;
// The dotted line out of a long runway's ends: five nautical miles, about
// where an aircraft on its way down is lined up with it.
constexpr float kApproachKm = 9.26f;
constexpr int kApproachFromZoom = 3;
// From the view in which runways are long enough to say where the airport is,
// its code has no square when they are drawn this near.
constexpr float kRunwayMarksKm = 2.5f;
constexpr int kRunwayMarksFromZoom = 4;

// The names of a setting's values, in the order of its enum.
const Str kFilterNames[] = {Str::FilterAll, Str::FilterAirborne, Str::FilterHigh, Str::FilterLow};
const Str kTrailNames[] = {Str::TrailsSelected, Str::TrailsAll, Str::TrailsRadar};
const Str kRunwayNames[] = {Str::RunwaysOff, Str::RunwaysOn, Str::RunwaysApproach};
const Str kReliefNames[] = {Str::RunwaysOff, Str::ReliefShaded, Str::ReliefTinted};

void haloText(Canvas& c, int x, int y, const char* s, Color col, Align a = Align::Left) {
    c.text(x + 1, y + 1, s, kBar, kFontRegular, a);
    c.text(x, y, s, col, kFontRegular, a);
}

// Small arrow pointing left (dir = -1) or right (dir = +1), centred on (x, y).
void arrow(Canvas& c, int x, int y, int dir, Color col) {
    for (int i = 0; i < 4; ++i) c.vline(x + dir * (1 - i), y - i, 2 * i + 1, col);
}

// Footer explaining what the keys do on the current screen.
void hints(Canvas& c, const char* leftRight, const char* ok) {
    c.fillRect(0, H - 13, W, 13, kBar);
    c.hline(0, H - 13, W, kRule);
    if (leftRight) {
        arrow(c, 6, H - 7, -1, kDim);
        arrow(c, 13, H - 7, 1, kDim);
        c.text(20, H - 4, leftRight, kDim);
    }
    if (ok) {
        const int w = Canvas::textWidth(ok);
        c.fillCircle(W - w - 9, H - 7, 2, kAmber);
        c.text(W - 4, H - 4, ok, kDim, kFontRegular, Align::Right);
    }
}

// "You are here": the place chosen, or the phone.
void youMarker(Canvas& c, int x, int y) {
    c.circle(x, y, 4, kYou);
    c.fillRect(x - 1, y - 1, 3, 3, kYou);
}

// The middle of a view moved away from the place: a cross, dark-edged so that
// it shows over any part of the map.
void cross(Canvas& c, int x, int y) {
    for (const Color col : {kBar, kWhite}) {
        const int t = col == kBar ? 1 : 0;  // the edge is one pixel wider all round
        c.fillRect(x - 6 - t, y - t, 4 + 2 * t, 1 + 2 * t, col);
        c.fillRect(x + 3 - t, y - t, 4 + 2 * t, 1 + 2 * t, col);
        c.fillRect(x - t, y - 6 - t, 1 + 2 * t, 4 + 2 * t, col);
        c.fillRect(x - t, y + 3 - t, 1 + 2 * t, 4 + 2 * t, col);
    }
}

// The arrow of the map being moved: from the middle (x, y) to where OK takes
// it, (dx, dy) away along an axis or a diagonal. Dark-edged, like the cross.
void moveArrow(Canvas& c, int x, int y, int dx, int dy) {
    const int sx = (dx > 0) - (dx < 0), sy = (dy > 0) - (dy < 0);
    const int steps = std::max(std::abs(dx), std::abs(dy));
    const bool diagonal = sx != 0 && sy != 0;
    for (const Color col : {kBar, kWhite}) {
        auto dot = [&](int px, int py) {
            if (col == kBar) c.fillRect(px - 1, py - 1, 3, 3, col);
            else c.pixel(px, py, col);
        };
        for (int i = diagonal ? 7 : 9; i < steps; ++i) dot(x + i * sx, y + i * sy);  // clear of the middle's marker
        const int tx = x + dx, ty = y + dy;
        if (diagonal) {  // the head: a corner, its point at the tip
            for (int i = 0; i <= 6; ++i) {
                for (int j = 0; i + j <= 6; ++j) dot(tx - i * sx, ty - j * sy);
            }
        } else {  // ... or a triangle
            for (int i = 0; i <= 4; ++i) {
                for (int j = -i; j <= i; ++j) dot(tx - i * sx + j * sy, ty - i * sy + j * sx);
            }
        }
    }
}

void row(Canvas& c, int y, const char* label, const char* value) {
    c.text(6, y, label, kDim);
    c.text(W - 6, y, value, kText, kFontRegular, Align::Right);
}

// Space kept between a label and its value.
constexpr int kGap = 6;

// Shortens `s` by whole letters until it is at most `room` pixels wide. For
// values that come from outside, such as a network or a place name: the texts
// of the interface are made to fit, and a test holds them to it.
void cut(char* s, int room, const Font& font = kFontRegular) {
    size_t n = std::strlen(s);
    while (n > 0 && Canvas::textWidth(s, font) > room) {
        do --n;
        while (n > 0 && (uint8_t(s[n]) & 0xC0) == 0x80);  // back to the first byte of the letter
        s[n] = 0;
    }
}

// A name from outside on one line or two: as many whole words as fit on the
// first, the rest on the second (when there may be one), cut where the room
// ends. A first word too long for a line is cut as well.
void wrap(const char* s, int room, const Font& font, bool two, char* first, char* second, size_t cap) {
    std::snprintf(first, cap, "%s", s);
    second[0] = 0;
    if (Canvas::textWidth(first, font) <= room) return;
    if (two) {
        for (size_t n = std::strlen(first); n > 0; --n) {
            if (first[n] != ' ') continue;
            first[n] = 0;
            if (Canvas::textWidth(first, font) > room) continue;
            std::snprintf(second, cap, "%s", s + n + 1);
            cut(second, room, font);
            return;
        }
        std::snprintf(first, cap, "%s", s);  // no space to break at
    }
    cut(first, room, font);
}

// The top of the pages about the selected aircraft: its name and, beside it,
// its type or the transponder code that says "emergency".
void aircraftTitle(Canvas& fb, const Aircraft& a) {
    char buf[24];
    const char* name = a.label(buf, sizeof buf);
    const int nameW = fb.text(6, 31, name, kWhite, kFontRegular, Align::Left, 2);
    const char* beside = a.emergency ? Aircraft::squawkOf(a.emergency) : a.type;
    if (6 + nameW + 4 + Canvas::textWidth(beside) <= W - 6) {
        fb.text(W - 6, 31, beside, a.emergency ? kWarn : kDim, kFontRegular, Align::Right);
    }
    fb.hline(6, 36, W - 12, a.emergency ? kWarn : kAmber);
}

// Under the title of the pages about a flight: from where to where, the two
// codes large and the cities under them.
void routeHeader(Canvas& fb, const Route& r) {
    fb.text(6, 57, r.from, kAmber, kFontRegular, Align::Left, 2);
    fb.text(W - 6, 57, r.to, kAmber, kFontRegular, Align::Right, 2);
    fb.hline(53, 51, 20, kDim);
    arrow(fb, 74, 51, 1, kDim);
    const char* fromName = cityName(r.fromName);
    const char* toName = cityName(r.toName);
    fb.text(6, 68, fromName, kDim);
    if (Canvas::textWidth(fromName) + Canvas::textWidth(toName) + 16 <= W) {
        fb.text(W - 6, 68, toName, kDim, kFontRegular, Align::Right);
    }
}

// The room for the value of a row() beside its label.
int roomBeside(const char* label) {
    return W - 12 - Canvas::textWidth(label) - kGap;
}

// A size the platform gives in MiB, written as the phone writes it: decimal
// units, one decimal place for gigabytes ("4.0 GB" for a 4 GB card).
// What the screens call each of the files the device downloads.
Str dataFileName(DataFile file) {
    switch (file) {
        case DataFile::Aircraft: return Str::AircraftData;
        case DataFile::Relief: return Str::ReliefLabel;
        case DataFile::Map:
        case DataFile::Count: break;
    }
    return Str::MapData;
}

void cardSize(int32_t mb, char* out, size_t cap) {
    const uint64_t bytes = uint64_t(mb) * 1024 * 1024;
    if (bytes >= 1000000000ull) {
        const unsigned tenths = unsigned((bytes + 50000000ull) / 100000000ull);
        std::snprintf(out, cap, "%u.%u GB", tenths / 10, tenths % 10);
    } else {
        std::snprintf(out, cap, "%u MB", unsigned((bytes + 500000) / 1000000));
    }
}

void title(Canvas& c, const char* text) {
    c.clear(kPanel);
    c.text(6, 31, text, kWhite, kFontRegular, Align::Left, 2);
    c.hline(6, 36, W - 12, kRule);
}

}  // namespace

// ----------------------------------------------------------------- map ------

MapStyle Ui::mapStyle() const {
    MapStyle style;
    style.maxPlaceRank = kPlaceRank[s_.zoom];
    style.maxAirportRank = kAirportRank[s_.zoom];
    style.showUrban = s_.zoom >= 2;
    style.maxRoadRank = kRoadRank[s_.zoom];
    style.showRail = kRail[s_.zoom];
    style.language = s_.language;
    if (s_.runways != Runways::Off) {
        const float pxPerKm = view().pxPerKm();
        style.maxRunwaySize = kRunwaySize[s_.zoom];
        style.runwayWidth = kRunwayWidth[s_.zoom];
        if (!style.runwayWidth) style.runwayMetersPerPx = 1000.0f / pxPerKm;
        style.showAprons = s_.zoom >= kApronsFromZoom;
        style.showTaxiways = s_.zoom >= kTaxiwaysFromZoom;
        if (s_.zoom >= kRunwayMarksFromZoom) style.runwayMarksPx = kRunwayMarksKm * pxPerKm;
        if (s_.runways == Runways::Approach && s_.zoom >= kApproachFromZoom) style.approachPx = kApproachKm * pxPerKm;
    }
    style.shadeLand = s_.relief != ReliefStyle::Off;
    style.tintLand = s_.relief == ReliefStyle::Tinted;
    return style;
}

// What to call the middle of the view: the city or town nearest to it among
// those the map shows at this zoom, else its coordinates.
void Ui::nameOfCenter(char* out, size_t cap) {
    const View v = view();
    bg_.setClip(0, kBarH, W, H - kBarH);  // the part of the screen the map is drawn in
    const bool named = map_ && map_->ok() && map_->nearestName(bg_, v, mapStyle(), out, cap);
    bg_.resetClip();
    if (!named) {
        std::snprintf(out, cap, "%.2f%c %.2f%c", std::fabs(v.center.lat), v.center.lat < 0 ? 'S' : 'N',
                      std::fabs(v.center.lon), v.center.lon < 0 ? 'W' : 'E');
    }
}

void Ui::refreshBackground() {
    const View v = view();
    // A relief that comes or goes with its card changes the picture as the setting does.
    const uint8_t relief = map_ && map_->hasRelief() ? uint8_t(s_.relief) : 0;
    if (bgValid_ && bgZoom_ == s_.zoom && bgLanguage_ == s_.language && bgRunways_ == s_.runways && bgRelief_ == relief) {
        // Re-render only when the centre moved by at least half a pixel.
        const double dy = std::fabs(v.center.lat - bgCenter_.lat) * v.pxPerDegLat();
        const double dx = std::fabs(wrap180(v.center.lon - bgCenter_.lon)) * v.pxPerDegLon();
        if (dx < 0.5 && dy < 0.5) return;
    }
    const MapStyle style = mapStyle();
    bg_.resetClip();
    bg_.clear(style.water);
    bg_.setClip(0, kBarH, W, H - kBarH);
    if (map_ && map_->ok()) {
        map_->render(bg_, v, style);
        map_->clearReserved();
        map_->reserve(v.cx - 6, v.cy - 6, v.cx + 7, v.cy + 7);  // keep the centre marker readable
        map_->reserve(0, H - 12, 80, H);                        // ... and the scale bar in its corner
        map_->renderLabels(bg_, v, style);
    }
    bg_.resetClip();
    bgValid_ = true;
    bgCenter_ = v.center;
    bgZoom_ = s_.zoom;
    bgLanguage_ = s_.language;
    bgRunways_ = s_.runways;
    bgRelief_ = relief;
}

// ---- paths: where an aircraft has been, and where it is going ---------------

namespace {

// From the newest quarter of a path to the oldest: it fades as it ages.
constexpr Color kTrailShade[4] = {hex(0xFFC233), hex(0xD9A630), hex(0xB0892E), hex(0x86692A)};
// How far ahead the selected aircraft's line reaches at each zoom, in minutes
// of flight, so that it is a good piece of the screen at an airliner's speed;
// and every how many minutes it has a mark across.
constexpr float kAheadMin[kZoomCount] = {15, 8, 5, 3, 2, 1, 1, 1};
constexpr int kMarkEveryMin[kZoomCount] = {5, 2, 1, 1, 1, 1, 1, 1};
// The paths go back in proportion: the selected aircraft's for one and a half
// times as long as its line reaches ahead, a tail for a third of it; the dots
// of the radar style are four, the line ahead of them a third as well.
constexpr float kTrailSecPerMin = 90, kTailSecPerMin = 20, kDotSecPerMin = 8;
constexpr int kDots = 4;

// Only what is flying has a path worth drawing: on the ground, or with no
// heading known, there is nothing to say about where it goes.
bool flying(const Aircraft& a) {
    return a.hasTrack && !a.onGround && a.gsKt >= 30;
}

// `edged`: with a dark edge, as the icons have, so that it stands out from
// the roads and the rivers it runs along and from whatever it crosses.
void drawTrail(Canvas& fb, const View& v, const Traffic& traffic, const Aircraft& a, float seconds, bool edged) {
    TrailSample s[Traffic::kTrailSamples];
    const int n = traffic.trail(a, seconds, s, Traffic::kTrailSamples);
    if (n < 2) return;
    float x0, y0;
    v.toScreen(s[0].pos, x0, y0);
    for (int i = 1; edged && i < n; ++i) {  // the whole edge first: no stretch darkens the one before
        float x1, y1;
        v.toScreen(s[i].pos, x1, y1);
        fb.line(x0, y0, x1, y1, kBar, 3);
        x0 = x1, y0 = y1;
    }
    v.toScreen(s[0].pos, x0, y0);
    const float quarter = seconds / 4;
    for (int i = 1; i < n; ++i) {
        float x1, y1;
        v.toScreen(s[i].pos, x1, y1);
        // A stretch is drawn in pieces, one for each shade it crosses: a long
        // straight one fades like a winding one.
        const float a0 = s[i - 1].ageSec, a1 = s[i].ageSec;
        for (int q = std::min(3, int(a0 / quarter)); q <= std::min(3, int(a1 / quarter)); ++q) {
            const float from = std::max(a0, float(q) * quarter), to = q == 3 ? a1 : std::min(a1, float(q + 1) * quarter);
            if (to <= from || a1 <= a0) continue;
            const float f0 = (from - a0) / (a1 - a0), f1 = (to - a0) / (a1 - a0);
            fb.line(x0 + (x1 - x0) * f0, y0 + (y1 - y0) * f0, x0 + (x1 - x0) * f1, y0 + (y1 - y0) * f1, kTrailShade[q]);
        }
        x0 = x1, y0 = y1;
    }
}

void drawDots(Canvas& fb, const View& v, const Traffic& traffic, const Aircraft& a, float everySec) {
    for (int k = 1; k <= kDots; ++k) {
        LatLon p;
        if (!traffic.trailAt(a, float(k) * everySec, p)) break;
        float x, y;
        v.toScreen(p, x, y);
        fb.pixel(int(std::lround(x)), int(std::lround(y)), kTrailShade[k - 1]);
    }
}

// Straight on at this speed for `minutes`: dashed, because it is a guess, from
// `startPx` away (clear of the icon), with a mark across every `markEveryMin`
// minutes (0: none). `edged` as for a trail.
void drawAhead(Canvas& fb, const View& v, const Aircraft& a, float minutes, int markEveryMin, float startPx, Color c,
               bool edged) {
    float x0, y0, x1, y1;
    v.toScreen(a.pos, x0, y0);
    v.toScreen(advance(a.pos, a.trackDeg, double(a.gsKt) * kKmPerNm / 60.0 * double(minutes)), x1, y1);
    const float len = std::hypot(x1 - x0, y1 - y0);
    if (len <= startPx) return;
    const float ux = (x1 - x0) / len, uy = (y1 - y0) / len;
    for (int pass = edged ? 0 : 1; pass < 2; ++pass) {  // the edge, then the line over it
        const Color ink = pass ? c : kBar;
        const int width = pass ? 1 : 3;
        for (float d = startPx; d < len; d += 5) {
            const float e = std::min(len, d + 3);
            fb.line(x0 + ux * d, y0 + uy * d, x0 + ux * e, y0 + uy * e, ink, width);
        }
        for (int m = markEveryMin; markEveryMin > 0 && float(m) <= minutes + 0.01f; m += markEveryMin) {
            const float d = len * float(m) / minutes;
            if (d <= startPx) continue;
            const float mx = x0 + ux * d, my = y0 + uy * d;
            fb.line(mx - uy * 3, my + ux * 3, mx + uy * 3, my - ux * 3, ink, width);
        }
    }
}

}  // namespace

void Ui::drawMap(Canvas& fb, const Status& st) {
    refreshBackground();
    fb.copyFrom(bg_);
    fb.setClip(0, kBarH, W, H - kBarH);
    const View v = view();
    const Aircraft* sel = current();

    // The place (or the phone) is in the middle, unless the map was moved
    // away from it: then it is wherever it falls, and a cross is in the middle.
    // Drawn over the background at every frame: the phone may move.
    {
        float fx, fy;
        v.toScreen(here(), fx, fy);
        if (fx > -8 && fx < W + 8 && fy > kBarH - 8 && fy < H + 8) youMarker(fb, int(std::lround(fx)), int(std::lround(fy)));
        if (moved_) cross(fb, v.cx, v.cy);
    }

    int visible = 0;
    for (int i = 0; i < traffic_.count(); ++i) {
        const Aircraft& a = traffic_.at(i);
        if (passes(a) && onScreen(a, v)) ++visible;
    }
    const bool labelAll = visible <= 8 && s_.zoom >= 2;
    const PlaneSprites& icons = visible > 12 ? *spritesSmall_ : *sprites_;

    // Icons first, callsigns afterwards: a callsign must not cover another
    // aircraft, another callsign or a name on the map.
    constexpr int kMaxLabels = 12;
    struct Box { int x0, y0, x1, y1; };
    struct Spot { int x, y; const Aircraft* a; };
    Spot spots[kMaxLabels];
    int spotCount = 0;

    auto plane = [&](const Aircraft& a, bool selected) {
        float fx, fy;
        v.toScreen(a.pos, fx, fy);
        if (fx < -8 || fx > W + 8 || fy < kBarH - 8 || fy > H + 8) return;
        const int x = int(std::lround(fx)), y = int(std::lround(fy));
        const Color col = a.emergency ? kWarn : a.onGround ? kGround : kAmber;
        if (a.hasTrack) {
            icons.draw(fb, x, y, a.trackDeg, col, kBar);
        } else {  // heading unknown: a plain marker
            fb.fillRect(x - 2, y - 2, 5, 5, kBar);
            fb.fillRect(x - 1, y - 1, 3, 3, col);
        }
        if (selected) fb.circle(x, y, 8, kWhite);
        // The selected aircraft has its name in the strip below: here it only keeps its place.
        if (spotCount < kMaxLabels) spots[spotCount++] = {x, y, selected ? nullptr : &a};
    };
    // The others' paths first, under every icon: what the setting gives them.
    const int zoom = std::max(0, std::min(kZoomCount - 1, int(s_.zoom)));
    const float ahead = kAheadMin[zoom];
    if (s_.trails != Trails::Selected) {
        for (int i = 0; i < traffic_.count(); ++i) {
            const Aircraft& a = traffic_.at(i);
            if (!passes(a) || a.hex == sel_ || !flying(a)) continue;
            float fx, fy;
            v.toScreen(a.pos, fx, fy);
            if (fx < -8 || fx > W + 8 || fy < kBarH - 8 || fy > H + 8) continue;
            if (s_.trails == Trails::All) {
                drawTrail(fb, v, traffic_, a, ahead * kTailSecPerMin, false);
            } else {
                drawDots(fb, v, traffic_, a, ahead * kDotSecPerMin);
                drawAhead(fb, v, a, ahead / 3, 0, 7, kTrailShade[2], false);
            }
        }
    }
    for (int i = 0; i < traffic_.count(); ++i) {
        const Aircraft& a = traffic_.at(i);
        if (passes(a) && a.hex != sel_) plane(a, false);
    }
    // The selected aircraft always has its path, whole, and over the other
    // aircraft: it is the one being followed, and a path broken by every icon
    // it passes is hard to follow. Only its own icon is above it.
    if (sel && flying(*sel)) {
        drawTrail(fb, v, traffic_, *sel, ahead * kTrailSecPerMin, true);
        drawAhead(fb, v, *sel, ahead, kMarkEveryMin[zoom], 10, kWhite, true);
    }
    if (sel) plane(*sel, true);

    if (labelAll) {
        // Above the scale, or the keys' hints, or the strip of what the map shows.
        const int lowest = screen_ == Screen::Look ? H - kStripH - 2 : screen_ == Screen::Move ? H - 15 : H - 10;
        auto overlaps = [](const Box& p, const Box& q) {
            return p.x0 < q.x1 && q.x0 < p.x1 && p.y0 < q.y1 && q.y0 < p.y1;
        };
        Box placed[kMaxLabels];
        int placedCount = 0;
        char buf[16];
        for (int n = 0; n < spotCount; ++n) {
            if (!spots[n].a) continue;
            const int x = spots[n].x, y = spots[n].y;
            const char* text = spots[n].a->label(buf, sizeof buf);
            const int w = Canvas::textWidth(text);
            // Right of the icon, else left, above, below. {left edge, text baseline}
            int tries[4][2] = {{x + 8, y + 3}, {x - 8 - w, y + 3}, {x - w / 2, y - 8}, {x - w / 2, y + 15}};
            // The sides where this aircraft's own path is drawn come last:
            // behind it a tail or the dots, ahead of it the radar style's line.
            if (s_.trails != Trails::Selected && flying(*spots[n].a)) {
                const float rad = spots[n].a->trackDeg * float(kPi) / 180.0f;
                const float dx = std::sin(rad), dy = -std::cos(rad);  // on the screen, where it is going
                const bool aheadToo = s_.trails == Trails::Radar;
                auto busy = [&](float along) { return along < -0.5f || (aheadToo && along > 0.5f); };
                const bool taken[4] = {busy(dx), busy(-dx), busy(-dy), busy(dy)};  // right, left, above, below
                int order[4], k = 0;
                for (int pass = 0; pass < 2; ++pass) {
                    for (int i = 0; i < 4; ++i) {
                        if (taken[i] == (pass == 1)) order[k++] = i;
                    }
                }
                int sorted[4][2];
                for (int i = 0; i < 4; ++i) sorted[i][0] = tries[order[i]][0], sorted[i][1] = tries[order[i]][1];
                std::memcpy(tries, sorted, sizeof tries);
            }
            for (const auto& t : tries) {
                const Box b{t[0] - 1, t[1] - 6, t[0] + w + 1, t[1] + 2};
                if (b.x0 < 0 || b.x1 > W || b.y0 < mapTop_ || b.y1 > lowest) continue;
                bool clash = map_ && map_->ok() && !map_->labelAreaFree(b.x0, b.y0, b.x1, b.y1);
                for (int i = 0; i < placedCount && !clash; ++i) clash = overlaps(b, placed[i]);
                for (int i = 0; i < spotCount && !clash; ++i) {
                    if (i == n) continue;
                    clash = overlaps(b, Box{spots[i].x - 6, spots[i].y - 6, spots[i].x + 7, spots[i].y + 7});
                }
                if (clash) continue;
                placed[placedCount++] = b;
                haloText(fb, t[0], t[1], text, kText);
                break;
            }
        }
    }

    if (screen_ == Screen::Move) {  // over the aircraft and their names: it is what the keys act on
        int dx, dy;
        moveOffset(dx, dy);
        moveArrow(fb, v.cx, v.cy, dx, dy);
    }

    char buf[16];
    if (sel) {
        fb.fillRect(0, H - kStripH, W, kStripH, kBar);
        fb.hline(0, H - kStripH, W, kAmber);
        fb.text(4, H - 15, sel->label(buf, sizeof buf), kWhite, kFontBold);
        const Route* r = routes_.find(sel->callsign);
        if (r && r->state == Route::State::Known && r->fits(sel->pos)) {
            char route[12];
            std::snprintf(route, sizeof route, "%s > %s", r->from, r->to);
            fb.text(W - 4, H - 15, route, kDim, kFontRegular, Align::Right);
        } else {
            fb.text(W - 4, H - 15, sel->type, kDim, kFontRegular, Align::Right);
        }
        // Altitude on the left, distance on the right, and the speed between
        // them when it fits: long metric numbers can fill the line.
        char t[20];
        fmt::altitudeShort(*sel, s_.units, t, sizeof t);
        const int left = 4 + fb.text(4, H - 4, t, kText);
        fmt::distance(distanceKm(here(), sel->pos), s_.units, t, sizeof t);
        const int right = W - 4 - fb.text(W - 4, H - 4, t, kText, kFontRegular, Align::Right);
        fmt::speed(*sel, s_.units, t, sizeof t);
        if (Canvas::textWidth(t) + 2 * kGap <= right - left) {
            fb.text((left + right) / 2, H - 4, t, kText, kFontRegular, Align::Center);
        }
    } else if (screen_ == Screen::Move) {
        hints(fb, tr(Str::HintTurn), tr(Str::HintGo));  // where the scale goes
    } else if (screen_ == Screen::Look) {
        // One thing the map shows and how it is now, over the keys' hints: the
        // map above is the answer to every change.
        const char* label = "";
        const char* value = "";
        switch (LookItem(lookIndex_ < lookCount() ? lookIndex_ : 0)) {  // (the relief may have gone with its card)
            case LookItem::Filter: label = tr(Str::FilterLabel), value = tr(kFilterNames[uint8_t(s_.filter)]); break;
            case LookItem::Trails: label = tr(Str::TrailsLabel), value = tr(kTrailNames[uint8_t(s_.trails)]); break;
            case LookItem::Runways: label = tr(Str::RunwaysLabel), value = tr(kRunwayNames[uint8_t(s_.runways)]); break;
            case LookItem::Relief: label = tr(Str::ReliefLabel), value = tr(kReliefNames[uint8_t(s_.relief)]); break;
            case LookItem::Count: break;
        }
        fb.fillRect(0, H - kStripH, W, kStripH, kBar);
        fb.hline(0, H - kStripH, W, kAmber);
        fb.text(4, H - 16, label, kDim);
        fb.text(W - 4, H - 16, value, kWhite, kFontRegular, Align::Right);
        hints(fb, tr(Str::HintItem), tr(Str::HintChange));
    } else {
        const bool nm = s_.units == Units::Nautical;
        const int bar = zoomScaleBarKm(s_.zoom);
        const int len = int(std::lround(bar * (nm ? kKmPerNm : 1.0) * v.pxPerKm()));
        fb.fillRect(4, H - 6, len, 1, kText);
        fb.fillRect(4, H - 8, 1, 3, kText);
        fb.fillRect(3 + len, H - 8, 1, 3, kText);
        char t[12];
        std::snprintf(t, sizeof t, "%d %s", bar, nm ? "NM" : "KM");
        haloText(fb, 8 + len, H - 3, t, kText);
    }

    drawBanner(fb, st);
    if (st.cardIncomingPct >= 0) {  // a file coming to the card: how far it got, under the bar
        fb.fillRect(0, mapTop_, W, 2, kRule);
        fb.fillRect(0, mapTop_, W * st.cardIncomingPct / 100, 2, kAmber);
    }
    fb.resetClip();
}

// A route alert: its picture and its word, large, over whatever was on the
// screen, until a key closes it. "+2": two more are waiting after it.
void Ui::drawRouteAlert(Canvas& fb) {
    const RouteAlertWatch::Note& note = routeWatch_.note();
    const int x0 = 6, y0 = kBarH + 6, w = W - 12, h = H - kBarH - 8;
    fb.shade(0, kBarH, W, H - kBarH, kBar, 170);
    fb.fillRect(x0, y0, w, h, kPanel);
    fb.rect(x0, y0, w, h, kAmber);
    constexpr int kIconScale = 3;
    drawAlertIcon(fb, W / 2 - kAlertIconSize * kIconScale / 2, y0 + 10, note.icon, kIconScale, kAmber, kText);
    const int scale = Canvas::textWidth(note.label, kFontBold, 3) <= w - 8 ? 3 : 2;
    fb.text(W / 2, y0 + 93, note.label, kWhite, kFontBold, Align::Center, scale);
    if (routeWatch_.waiting() > 1) {
        char more[16];
        std::snprintf(more, sizeof more, "+%d", routeWatch_.waiting() - 1);
        fb.text(x0 + w - 4, y0 + 11, more, kDim, kFontRegular, Align::Right);
    }
    fb.hline(x0 + 4, y0 + h - 18, w - 8, kRule);
    fb.text(W / 2, y0 + h - 6, tr(Str::HintClose), kDim, kFontRegular, Align::Center);
}

void Ui::drawToast(Canvas& fb) {
    const int w = Canvas::textWidth(toast_) + 12;
    fb.fillRect((W - w) / 2, H - 42, w, 14, kBar);
    fb.text(W / 2, H - 32, toast_, kText, kFontRegular, Align::Center);
}

// What the map cannot show by itself: no connection, or data that is late.
// Without a connection it is a line under the status bar, which leaves the map
// and its keys as they are: the last aircraft received can still be looked at,
// and the map moved.
void Ui::drawBanner(Canvas& fb, const Status& st) {
    auto small = [&](const char* text, Color col) {
        const int w = Canvas::textWidth(text) + 10;
        fb.fillRect((W - w) / 2, kBarH + 4, w, 13, kBar);
        fb.text(W / 2, kBarH + 13, text, col, kFontRegular, Align::Center);
    };
    char ageText[28];
    if (noLinkNotice(st)) {
        fb.fillRect(0, kBarH, W, kNoticeH, kBar);
        fb.hline(0, kBarH, W, kRule);
        fb.hline(0, kBarH + kNoticeH - 1, W, kWarn);
        if (st.hasData) {
            fb.text(4, kBarH + 9, tr(Str::NoLink), kWarn);
            fmt::ageShort(st.dataAgeSec, ageText, sizeof ageText);
            fb.text(W - 4, kBarH + 9, ageText, kDim, kFontRegular, Align::Right);
        } else {  // a new device, with no network saved and no phone yet: what to do
            fb.text(W / 2, kBarH + 9, tr(Str::OpenApp), kWarn, kFontRegular, Align::Center);
        }
    } else if (st.link == LinkKind::None) {
        small(tr(Str::WifiConnecting), kText);
    } else if (!st.hasData) {
        small(tr(Str::Loading), kText);
    } else if (st.dataAgeSec > 45) {
        fmt::age(st.dataAgeSec, ageText, sizeof ageText);
        small(ageText, kWarn);
    }
}

// -------------------------------------------------------------- detail ------

void Ui::drawDetail(Canvas& fb) {
    const Aircraft* a = current();
    fb.clear(kPanel);
    if (!a) return;
    aircraftTitle(fb, *a);

    const Route* r = routes_.find(a->callsign);
    // A route the aircraft cannot be flying (an old entry in the database) is not shown.
    if (r && r->state == Route::State::Known && r->fits(a->pos)) {
        routeHeader(fb, *r);
    } else {
        const bool pending = r && r->state == Route::State::Pending;
        fb.text(W / 2, 58, tr(pending ? Str::RouteSearching : Str::RouteUnknown), kDim,
                kFontRegular, Align::Center);
    }
    fb.hline(6, 73, W - 12, kRule);

    char v[24];
    int y = 87;
    fmt::altitudeLong(*a, s_.units, v, sizeof v);
    row(fb, y, tr(Str::Altitude), v);
    fmt::speed(*a, s_.units, v, sizeof v);
    row(fb, y += 11, tr(Str::Speed), v);
    if (a->hasTrack) std::snprintf(v, sizeof v, "%ld°", std::lround(a->trackDeg) % 360);
    else std::snprintf(v, sizeof v, "--");
    row(fb, y += 11, tr(Str::Track), v);
    fmt::verticalRate(*a, s_.units, v, sizeof v);
    row(fb, y += 11, tr(a->vrateFpm < -25 ? Str::Descent : Str::Climb), v);
    fmt::distance(distanceKm(here(), a->pos), s_.units, v, sizeof v);
    row(fb, y += 11, tr(Str::Distance), v);
    row(fb, y += 11, tr(Str::Registration), a->reg[0] ? a->reg : "--");

    pageHints(fb);
}

// Under the pages about an aircraft: the side keys turn them, with a mark for
// each page there is and the one shown filled; OK goes back to the map.
void Ui::pageHints(Canvas& fb) const {
    Screen pages[kAircraftPagesMax];
    const int n = aircraftPages(pages);
    hints(fb, n > 1 ? tr(Str::HintPage) : nullptr, tr(Str::HintMap));
    if (n < 2) return;
    int x = 20 + Canvas::textWidth(tr(Str::HintPage)) + 4;
    for (int i = 0; i < n; ++i, x += 6) {
        if (pages[i] == screen_) fb.fillRect(x, H - 9, 4, 4, kText);
        else fb.fillRect(x + 1, H - 8, 2, 2, kDim);
    }
}

// How far along its route the aircraft is, and when it would land.
void Ui::drawRoute(Canvas& fb, const Status& st) {
    const Aircraft* a = current();
    fb.clear(kPanel);
    if (!a) return;
    aircraftTitle(fb, *a);
    const Route* r = routeOfSelected();
    if (!r) return;
    routeHeader(fb, *r);

    AircraftInfo::Type type;
    const bool known = knowsAircraft() && info_->type(a->type, type);
    const RouteProgress p = routeProgress(*a, *r, known ? type.engineKind : 0);
    // A bar from one airport to the other, filled as far as the aircraft has come.
    const double whole = p.flownKm + p.toGoKm;
    const int x0 = 6, x1 = W - 7, at = x0 + int(std::lround((whole > 1 ? p.flownKm / whole : 0) * (x1 - x0)));
    fb.hline(x0, 78, x1 - x0 + 1, kRule);
    fb.fillRect(x0, 77, at - x0 + 1, 3, kAmber);
    fb.fillRect(at - 1, 75, 3, 7, kWhite);

    char v[24];
    int y = 95;
    fmt::distance(p.flownKm, s_.units, v, sizeof v);
    row(fb, y, tr(Str::Flown), v);
    fmt::distance(p.toGoKm, s_.units, v, sizeof v);
    row(fb, y += 11, tr(Str::ToGo), v);
    // The two times are estimates, and say so with their sign.
    if (p.minutesLeft < 0) std::snprintf(v, sizeof v, "--");
    else if (p.minutesLeft < 60) std::snprintf(v, sizeof v, "~%d MIN", p.minutesLeft);
    else std::snprintf(v, sizeof v, "~%d H %02d", p.minutesLeft / 60, p.minutesLeft % 60);
    row(fb, y += 11, tr(Str::TimeLeft), v);
    if (p.minutesLeft >= 0 && st.timeValid) {
        const int landing = (st.hour * 60 + st.minute + p.minutesLeft) % (24 * 60);  // by the device's clock
        std::snprintf(v, sizeof v, "~%02d:%02d", landing / 60, landing % 60);
    } else {
        std::snprintf(v, sizeof v, "--");
    }
    row(fb, y += 11, tr(Str::Arrival), v);
    pageHints(fb);
}

// What the selected aircraft is: the name of its type and the airline, from
// the tables on the card, over what the type says about it.
void Ui::drawAircraft(Canvas& fb) {
    const Aircraft* a = current();
    fb.clear(kPanel);
    if (!a) return;
    aircraftTitle(fb, *a);

    AircraftInfo::Type type;
    const bool known = knowsAircraft() && info_->type(a->type, type);
    const char* airline = knowsAircraft() ? info_->airline(a->callsign) : nullptr;

    // The rows under the names: those the type has something to say for.
    static const char kKinds[] = "SAHGT";
    static const Str kKindNames[] = {Str::KindSeaplane, Str::KindAmphibian, Str::KindHelicopter, Str::KindGyrocopter,
                                     Str::KindTiltrotor};
    static const char kWeights[] = "LMHJ";
    static const Str kWeightNames[] = {Str::WeightLight, Str::WeightMedium, Str::WeightHeavy, Str::WeightSuper};
    const char* kindAt = type.kind ? std::strchr(kKinds, type.kind) : nullptr;  // an ordinary aeroplane is not said
    const char* weightAt = type.weight ? std::strchr(kWeights, type.weight) : nullptr;
    char engines[24] = "";
    if (type.engines == '0') {
        std::snprintf(engines, sizeof engines, "%s", tr(Str::EnginesNone));
    } else if (type.engines) {
        const Str turbine = type.kind == 'H' || type.kind == 'G' ? Str::EngineTurbine : Str::EngineTurboprop;
        const Str engineKind = type.engineKind == 'J' ? Str::EngineJet : type.engineKind == 'T' ? turbine
                               : type.engineKind == 'P' ? Str::EnginePiston
                               : type.engineKind == 'E' ? (type.engines == '1' ? Str::EngineElectric : Str::EngineElectricMany)
                               : type.engineKind == 'R' ? Str::EngineRocket : Str::Count;
        // 'C': two engines that turn one propeller.
        std::snprintf(engines, sizeof engines, "%c%s%s", type.engines == 'C' ? '2' : type.engines,
                      engineKind == Str::Count ? "" : " ", engineKind == Str::Count ? "" : tr(engineKind));
    }
    const int rows = 2 + (kindAt ? 1 : 0) + (engines[0] ? 1 : 0) + (weightAt ? 1 : 0);

    // The names take a line each, and a second one as long as the rows leave room for it.
    constexpr int kRoom = W - 12, kLine = 10, kRowPitch = 11, kLastRowY = 142;
    int spare = (kLastRowY - 87 - (rows - 1) * kRowPitch) / kLine;
    char first[64], second[64];
    int y = 51;
    if (known && type.name[0]) {
        wrap(type.name, kRoom, kFontBold, spare > 0, first, second, sizeof first);
        fb.text(6, y, first, kWhite, kFontBold);
        if (second[0]) {
            fb.text(6, y += kLine, second, kWhite, kFontBold);
            --spare;
        }
    } else {
        fb.text(airline ? 6 : W / 2, airline ? y : 58, tr(Str::TypeUnknown), kDim, kFontRegular,
                airline ? Align::Left : Align::Center);
    }
    y += 12;
    if (airline) {
        wrap(airline, kRoom, kFontRegular, spare > 0, first, second, sizeof first);
        fb.text(6, y, first, kDim);
        if (second[0]) fb.text(6, y += kLine, second, kDim);
    }
    fb.hline(6, y += 10, W - 12, kRule);

    y += 3;
    row(fb, y += kRowPitch, tr(Str::Registration), a->reg[0] ? a->reg : "--");
    if (kindAt) row(fb, y += kRowPitch, tr(Str::Kind), tr(kKindNames[kindAt - kKinds]));
    if (engines[0]) row(fb, y += kRowPitch, tr(Str::Engines), engines);
    if (weightAt) row(fb, y += kRowPitch, tr(Str::Weight), tr(kWeightNames[weightAt - kWeights]));
    char v[12];
    // An address the receiving network made up, for an aircraft that sends none, is marked as the network marks it.
    std::snprintf(v, sizeof v, "%s%06lX", a->hex & 0x01000000 ? "~" : "", static_cast<unsigned long>(a->hex & 0xFFFFFF));
    row(fb, y += kRowPitch, tr(Str::IcaoAddress), v);

    pageHints(fb);
}

// ---------------------------------------------------------------- menu ------

void Ui::drawMenu(Canvas& fb, const Status& st) {
    (void)st;
    title(fb, tr(Str::Menu));
    MenuItem items[kMenuMax];
    const int count = menuItems(items);
    if (menuIndex_ >= count) menuIndex_ = count - 1;
    constexpr int kRows = 6, kPitch = 15, kTopY = 42;
    if (menuTop_ > count - kRows) menuTop_ = std::max(0, count - kRows);
    static const Str kUnitNames[] = {Str::UnitsAviation, Str::UnitsMetric, Str::UnitsNautical};
    for (int row = 0; row < kRows && menuTop_ + row < count; ++row) {
        const int i = menuTop_ + row;
        char value[24] = "";
        const char* label = "";
        auto after = [&](unsigned seconds) {  // a time without keys: "30 S", "5 MIN", or never
            if (seconds == 0) std::snprintf(value, sizeof value, "%s", tr(Str::Never));
            else if (seconds % 60 == 0) std::snprintf(value, sizeof value, "%u MIN", seconds / 60);
            else std::snprintf(value, sizeof value, "%u S", seconds);
        };
        switch (items[i]) {
            case MenuItem::Place:
                label = tr(Str::Place);
                std::snprintf(value, sizeof value, "%s", moved_ ? tr(Str::Moved) : followingPhone() ? tr(Str::FollowPhone)
                              : s_.places[std::min<int>(s_.activePlace, s_.placeCount - 1)].name);
                break;
            case MenuItem::Move: label = tr(Str::MoveMap); break;
            case MenuItem::SavePlace: label = tr(Str::SavePlace); break;
            case MenuItem::Brightness:
                label = tr(Str::Screen);
                std::snprintf(value, sizeof value, "%d%%", s_.brightness);
                break;
            case MenuItem::Look: label = tr(Str::MapLook); break;
            case MenuItem::DimAfter:
                label = tr(Str::DimAfter);
                after(s_.dimAfterSec);
                break;
            case MenuItem::SleepAfter:
                label = tr(Str::SleepAfter);
                after(s_.screenTimeoutSec);
                break;
            case MenuItem::OffAfter:
                label = tr(Str::OffAfter);
                after(s_.offAfterSec);
                break;
            case MenuItem::Units:
                label = tr(Str::UnitsLabel);
                std::snprintf(value, sizeof value, "%s", tr(kUnitNames[uint8_t(s_.units) % 3]));
                break;
            case MenuItem::DataEvery:
                label = tr(Str::DataEvery);
                std::snprintf(value, sizeof value, "%d S", s_.refreshSec);
                break;
            case MenuItem::Sound:
                label = tr(Str::Sound);
                std::snprintf(value, sizeof value, "%s", tr(s_.volume == 0 ? Str::SoundOff : s_.volume <= 30 ? Str::SoundLow
                                                           : s_.volume <= 60 ? Str::SoundMid : Str::SoundHigh));
                break;
            case MenuItem::Phone:
                label = tr(Str::PhoneLabel);
                std::snprintf(value, sizeof value, "%s", tr(s_.phoneAlways ? Str::PhoneAlways : Str::PhoneWhenNeeded));
                break;
            case MenuItem::Language:
                label = tr(Str::LanguageLabel);
                std::snprintf(value, sizeof value, "%s", languageName(s_.language));
                break;
            case MenuItem::Info: label = tr(Str::Info); break;
            case MenuItem::Card:
                label = tr(Str::Card);
                if (cardMb_ >= 0) cardSize(cardMb_, value, sizeof value);
                else std::snprintf(value, sizeof value, "%s", cardMb_ == -2 ? tr(Str::CardBad)
                                   : cardMb_ == -3 ? tr(Str::CardEjected) : "--");
                break;
            case MenuItem::Update:
                label = tr(Str::Update);
                std::snprintf(value, sizeof value, "%s", updateVersion_);
                break;
            case MenuItem::PowerOff: label = tr(Str::PowerOff); break;
        }
        if (items[i] == MenuItem::Place || items[i] == MenuItem::Update) {  // named outside the device
            cut(value, W - 16 - Canvas::textWidth(label, kFontBold) - kGap);
        }
        const int y = kTopY + row * kPitch;
        const bool on = i == menuIndex_;
        if (on) fb.fillRect(3, y, W - 8, 14, kAmber);
        fb.text(7, y + 10, label, on ? kAmberInk : kText, on ? kFontBold : kFontRegular);
        fb.text(W - 9, y + 10, value, on ? kAmberInk : kDim, kFontRegular, Align::Right);
    }
    // Where we are in the list, when it does not fit.
    if (count > kRows) {
        const int trackH = kRows * kPitch - 1;
        const int barH = std::max(8, trackH * kRows / count);
        const int barY = kTopY + (trackH - barH) * menuTop_ / (count - kRows);
        fb.fillRect(W - 3, kTopY, 2, trackH, kRule);
        fb.fillRect(W - 3, barY, 2, barH, kDim);
    }
    hints(fb, tr(Str::HintItem), tr(Str::HintChange));
}

void Ui::drawInfo(Canvas& fb, const Status& st) {
    title(fb, tr(Str::Info));
    char v[24];
    int y = 48;
    const Str link = st.link == LinkKind::Wifi ? Str::LinkWifi
                     : st.link == LinkKind::Phone ? Str::LinkPhone : Str::LinkNone;
    row(fb, y, tr(Str::Link), tr(link));
    std::snprintf(v, sizeof v, "%s", st.ssid[0] ? st.ssid : "--");
    cut(v, roomBeside(tr(Str::Network)));
    row(fb, y += 10, tr(Str::Network), v);
    row(fb, y += 10, tr(Str::Address), st.ip[0] ? st.ip : "--");
    // With this screen open Bluetooth is on: the line says when the phone has come in.
    row(fb, y += 10, tr(Str::PhoneLabel), tr(st.phoneConnected ? Str::PhoneConnected : Str::PhoneWaiting));
    if (st.batteryPct >= 0) std::snprintf(v, sizeof v, "%d%%", st.batteryPct);
    else std::snprintf(v, sizeof v, "--");
    row(fb, y += 10, tr(Str::Battery), v);
    row(fb, y += 10, tr(Str::MapData), tr(!st.mapOk ? Str::Missing : st.mapOnCard ? Str::MapOnCard : Str::Present));
    if (st.cardMb >= 0) cardSize(st.cardMb, v, sizeof v);
    else std::snprintf(v, sizeof v, "%s", st.cardMb == -2 ? tr(Str::CardBad) : st.cardMb == -3 ? tr(Str::CardEjected) : "--");
    row(fb, y += 10, tr(Str::Card), v);
    std::snprintf(v, sizeof v, "%d", traffic_.count());
    row(fb, y += 10, tr(Str::Aircraft), v);
    std::snprintf(v, sizeof v, "%s", st.version);
    cut(v, roomBeside(tr(Str::Version)));
    row(fb, y += 10, tr(Str::Version), v);
    // Under the rows, as a note: the runways and the airports' ground are OpenStreetMap's.
    if (st.mapOk) fb.text(W / 2, y + 14, tr(Str::MapCredit), kDim, kFontRegular, Align::Center);
    hints(fb, nullptr, tr(Str::HintBack));
}

// ---------------------------------------------------------------- card ------

void Ui::drawCard(Canvas& fb, const Status& st) {
    title(fb, tr(Str::Card));
    char v[24];
    int y = 48;
    const Str state = st.cardMb >= 0 ? Str::CardReady : st.cardMb == -2 ? Str::CardBad
                      : st.cardMb == -3 ? Str::CardEjected : Str::Missing;
    row(fb, y, tr(Str::CardState), tr(state));
    if (st.cardMb >= 0) {
        cardSize(st.cardMb, v, sizeof v);
        row(fb, y += 10, tr(Str::CardTotal), v);
        if (st.cardFreeMb >= 0) cardSize(st.cardFreeMb, v, sizeof v);
        else std::snprintf(v, sizeof v, "--");
        row(fb, y += 10, tr(Str::CardFree), v);
    }
    row(fb, y += 10, tr(Str::MapData), tr(!st.mapOk ? Str::Missing : st.mapOnCard ? Str::MapOnCard : Str::Present));
    const bool note = toastUntil_ && int32_t(nowMs_ - toastUntil_) <= 0;
    if (st.cardIncomingPct >= 0) {
        // A file on its way. One of several from the list says which: "MAP 1 OF 2".
        char label[24];
        if (st.cardIncomingFromWifi && st.dataFileCount > 1) {
            std::snprintf(label, sizeof label, "%s %d %s %d", tr(dataFileName(st.dataFile)), st.dataFileNo, tr(Str::Of),
                          st.dataFileCount);
        } else {
            std::snprintf(label, sizeof label, "%s", tr(st.cardIncomingFromWifi ? Str::FromWifi : Str::FromPhone));
        }
        std::snprintf(v, sizeof v, "%d%%", st.cardIncomingPct);
        row(fb, y += 10, label, v);
        fb.fillRect(6, y + 4, W - 12, 2, kRule);
        fb.fillRect(6, y + 4, (W - 12) * st.cardIncomingPct / 100, 2, kAmber);
    } else if (st.cardMb >= 0 && st.link == LinkKind::Wifi && (st.dataNews != DataNews::Unknown || dataOutcome_ < 0)) {
        // What the project's list of files says of this card's. A download asked
        // from here that failed stays written: whoever looks away for the minute
        // and a half it takes still finds it said.
        Color color = kText;
        if (st.dataNews == DataNews::NoAnswer) {
            std::snprintf(v, sizeof v, "%s", tr(Str::DataNoAnswer));
            color = kWarn;
        } else if (dataOutcome_ < 0) {
            std::snprintf(v, sizeof v, "%s", tr(Str::DataFailed));
            color = kWarn;
        } else if (st.dataNews == DataNews::New) {
            // In megabytes as the card's sizes are; a small file in kilobytes, and never "0 KB".
            const uint64_t bytes = uint64_t(st.dataNewKb) * 1024;
            if (bytes < 999500) {
                std::snprintf(v, sizeof v, "%s %u KB", tr(Str::DataNew), unsigned(std::max<uint64_t>((bytes + 500) / 1000, 1)));
            } else {
                std::snprintf(v, sizeof v, "%s %u MB", tr(Str::DataNew), unsigned((bytes + 500000) / 1000000));
            }
            color = kAmber;
        } else {
            std::snprintf(v, sizeof v, "%s", tr(st.dataNews == DataNews::Checking ? Str::DataChecking : Str::DataUpToDate));
            if (st.dataNews == DataNews::Checking) color = kDim;
        }
        fb.text(6, y += 10, tr(Str::DataLabel), kDim);
        fb.text(W - 6, y, v, color, kFontRegular, Align::Right);
    }

    // What can be done, at the bottom, chosen like the rows of the menu. While
    // a note is up (formatting, looking for the card) the rows give way to it.
    CardDo actions[kCardDoMax];
    const int count = cardActions(actions);
    if (cardRow_ >= count) cardRow_ = 0;
    constexpr int kPitch = 15;
    const int top = H - 13 - 4 - count * kPitch;
    for (int i = 0; i < count && !note; ++i) {
        const bool on = i == cardRow_;
        const bool sure = on && actions[i] == CardDo::Format && formatArmed();
        const Str label = actions[i] == CardDo::Eject    ? Str::CardEject
                          : actions[i] == CardDo::Mount  ? Str::CardMount
                          : actions[i] == CardDo::GetData ? Str::CardGetData
                          : sure                         ? Str::CardFormatSure
                                                         : Str::CardFormat;
        const int ry = top + i * kPitch;
        if (on) fb.fillRect(3, ry, W - 6, 14, sure ? kWarn : kAmber);
        fb.text(7, ry + 10, tr(label), on ? kAmberInk : kText, on ? kFontBold : kFontRegular);
    }
    hints(fb, count > 1 ? tr(Str::HintItem) : nullptr, tr(formatArmed() ? Str::HintConfirm : Str::HintDo));
}

// ------------------------------------------------------------- pairing ------

void Ui::drawPairing(Canvas& fb, const Status& st) {
    fb.clear(kPanel);
    fb.text(W / 2, 42, tr(Str::NewPhone), kWhite, kFontBold, Align::Center);
    fb.text(W / 2, 66, tr(Str::Code), kDim, kFontRegular, Align::Center);
    char code[12];
    std::snprintf(code, sizeof code, "%03u %03u", unsigned(st.passkey / 1000 % 1000), unsigned(st.passkey % 1000));
    fb.text(W / 2, 90, code, kAmber, kFontRegular, Align::Center, 2);
    fb.text(W / 2, 114, tr(Str::PairLine1), kDim, kFontRegular, Align::Center);
    fb.text(W / 2, 125, tr(Str::PairLine2), kDim, kFontRegular, Align::Center);
}

// ------------------------------------------------------ firmware update ------

void Ui::drawUpdating(Canvas& fb, const Status& st) {
    fb.clear(kPanel);
    fb.text(W / 2, 52, tr(Str::Updating), kWhite, kFontBold, Align::Center);
    if (st.updatePercent < 0) {
        fb.text(W / 2, 90, tr(Str::UpdateFailed), kWarn, kFontRegular, Align::Center);
        return;
    }
    char v[8];
    std::snprintf(v, sizeof v, "%d%%", st.updatePercent);
    fb.text(W / 2, 88, v, kAmber, kFontRegular, Align::Center, 2);
    fb.fillRect(14, 100, W - 28, 5, kRule);
    fb.fillRect(14, 100, (W - 28) * st.updatePercent / 100, 5, kAmber);
    fb.text(W / 2, 124, tr(Str::UpdateWait), kDim, kFontRegular, Align::Center);
}

// ---------------------------------------------------------- status bar ------

void Ui::drawStatusBar(Canvas& fb, const Status& st) {
    fb.fillRect(0, 0, W, kBarH, kBar);
    const Color dot = st.link == LinkKind::Phone ? kYou : st.link == LinkKind::Wifi ? kWifi : kWarn;
    fb.fillCircle(6, 5, 2, dot);
    char t[12];
    int n = 0;
    for (int i = 0; i < traffic_.count(); ++i) {
        if (passes(traffic_.at(i))) ++n;
    }
    if (st.hasData) std::snprintf(t, sizeof t, "%d", n);
    else std::snprintf(t, sizeof t, "--");
    fb.text(12, 9, t, kText);
    if (st.timeValid) std::snprintf(t, sizeof t, "%02d:%02d", st.hour, st.minute);
    else std::snprintf(t, sizeof t, "--:--");
    fb.text(W / 2, 9, t, kText, kFontRegular, Align::Center);
    if (st.batteryPct >= 0) {
        fb.rect(109, 2, 14, 7, kText);
        fb.fillRect(123, 4, 2, 3, kText);
        const int fill = std::max(1, (st.batteryPct * 10 + 50) / 100);
        fb.fillRect(111, 4, fill, 3, st.batteryPct <= 15 ? kWarn : kText);
    }
}

}  // namespace pr
