#include "pr/basemap.h"

#include "pr/relief.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace pr {

namespace {

constexpr uint32_t kHeaderSize = 32;
constexpr uint32_t kLodEntrySize = 16;
constexpr uint32_t kPlaceSize = 56;
constexpr uint32_t kPlaceText = 10;  // where the names start in a city's record (46 bytes of them)
constexpr uint32_t kAirportSize = 16;
constexpr int kMaxAirportLabels = 6;
constexpr int kMaxPlaceLabels = 6;
constexpr uint16_t kLodHasNames = 1;  // the tiles of this level carry towns and airfields
// An index this small is kept in memory; a larger one is read a block at a
// time, which costs one or two reads per redraw instead of a second at start-up.
constexpr uint32_t kKeepIndexBytes = 64 * 1024;

inline uint16_t rd16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
inline uint32_t rd32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
inline int32_t rdi32(const uint8_t* p) { return int32_t(rd32(p)); }

// Around the view, in the units of the world's lists (degrees x 100 000) and
// with a wide margin: a record outside it is not worth placing. Integers
// only: the lists hold thousands of records, and the chip has no hardware for
// doubles.
struct Window {
    int32_t lat, lon, halfLat, halfLon;
    bool contains(const uint8_t* record) const {
        const int64_t dLat = int64_t(rdi32(record)) - lat;
        int64_t dLon = int64_t(rdi32(record + 4)) - lon;
        if (dLon > 18000000) dLon -= 36000000;
        if (dLon < -18000000) dLon += 36000000;
        return (dLat < 0 ? -dLat : dLat) <= halfLat && (dLon < 0 ? -dLon : dLon) <= halfLon;
    }
};

// Walks the records of one rank in one of the world's lists (a city's or an
// airport's, `size` bytes each), from record `next`, a chunk at a time. `take`
// gets each record inside `window` and says whether it placed it. Stops at the
// end of the rank, or when `room` is used up; returns the record it stopped at.
// Only one read is open at a time: the chunk stays valid while `take` runs.
template <typename Take>
uint32_t walkRank(MapSource& src, uint32_t offset, uint32_t count, uint32_t size, uint32_t next, int rank,
                  const Window& window, int& room, Take take) {
    constexpr uint32_t kChunk = 128;
    while (next < count && room > 0) {
        const uint32_t n = std::min(kChunk, count - next);
        const uint8_t* p = src.read(offset + next * size, n * size);
        if (!p) return count;
        for (uint32_t k = 0; k < n; ++k, ++next, p += size) {
            if (int(p[8]) > rank) return next;
            if (window.contains(p) && take(p) && --room == 0) return next + 1;
        }
    }
    return next;
}

LatLon recordPos(const uint8_t* record) { return {rdi32(record) / 1e5, rdi32(record + 4) / 1e5}; }

// The window of the world's lists worth looking at for the clip rectangle.
Window around(const Canvas& canvas, const View& view) {
    return {int32_t(std::lround(view.center.lat * 1e5)), int32_t(std::lround(view.center.lon * 1e5)),
            int32_t(std::min(18e6, (canvas.clipY1() - canvas.clipY0()) / view.pxPerDegLat() * 1e5)),
            int32_t(std::min(18e6, (canvas.clipX1() - canvas.clipX0()) / view.pxPerDegLon() * 1e5))};
}

// A place's names (FORMAT.md): the English one, then, after a zero, the
// Italian one when it is another name. Copies the one for `language` into
// `out`. A name longer than `cap` - 1 bytes comes out empty: a name the map
// should not hold is left out rather than shown cut.
void pickName(const uint8_t* text, uint32_t len, Language language, char* out, uint32_t cap) {
    const uint8_t* end = text + len;
    const uint8_t* from = text;
    const uint8_t* to = static_cast<const uint8_t*>(std::memchr(from, 0, len));
    if (!to) to = end;
    if (language == Language::Italian && to + 1 < end && to[1]) {
        from = to + 1;
        to = static_cast<const uint8_t*>(std::memchr(from, 0, size_t(end - from)));
        if (!to) to = end;
    }
    const uint32_t n = uint32_t(to - from);
    if (n >= cap) {
        out[0] = 0;
        return;
    }
    std::memcpy(out, from, n);
    out[n] = 0;
}

// Fills the pixels whose centre lies inside [x0, x1) x [y0, y1): the same
// rule PolyFill uses, so tile backgrounds and polygons meet without seams.
void fillRectF(Canvas& c, float x0, float y0, float x1, float y1, Color col) {
    const int xa = int(std::ceil(std::max(x0, -1e6f) - 0.5f));
    const int xb = int(std::ceil(std::min(x1, 1e6f) - 0.5f));
    const int ya = int(std::ceil(std::max(y0, -1e6f) - 0.5f));
    const int yb = int(std::ceil(std::min(y1, 1e6f) - 0.5f));
    c.fillRect(xa, ya, xb - xa, yb - ya, col);
}

}  // namespace

bool Basemap::open(MapSource* source) {
    src_ = nullptr;
    lodCount_ = 0;
    if (!source || source->size() < kHeaderSize) return false;
    const uint8_t* h = source->read(0, kHeaderSize);
    if (!h || std::memcmp(h, "PRBM", 4) != 0 || rd16(h + 4) != kMapFormatVersion) return false;
    const int lods = rd16(h + 6);
    const uint32_t placesOffset = rd32(h + 8), placesCount = rd32(h + 12);
    const uint32_t airportsOffset = rd32(h + 16), airportsCount = rd32(h + 20);
    const uint32_t fileSize = rd32(h + 24);
    if (lods < 1 || lods > 4 || fileSize > source->size()) return false;
    if (uint64_t(placesOffset) + uint64_t(placesCount) * kPlaceSize > fileSize) return false;
    if (uint64_t(airportsOffset) + uint64_t(airportsCount) * kAirportSize > fileSize) return false;

    const uint8_t* t = source->read(kHeaderSize, uint32_t(lods) * kLodEntrySize);
    if (!t) return false;
    for (int i = 0; i < lods; ++i) {
        const uint8_t* e = t + i * kLodEntrySize;
        Lod& l = lods_[i];
        l.tileDeg = rd16(e) / 100.0f;
        l.cols = rd16(e + 2);
        l.rows = rd16(e + 4);
        l.flags = rd16(e + 6);
        l.minMetersPerPx = rd32(e + 8);
        l.indexOffset = rd32(e + 12);
        if (l.tileDeg <= 0 || !l.cols || !l.rows) return false;
        if (uint64_t(l.indexOffset) + uint64_t(l.cols) * l.rows * 8 > fileSize) return false;
    }
    // What every redraw goes through: the tile indexes and the two lists of names.
    for (int i = 0; i < lods; ++i) {
        const uint32_t bytes = uint32_t(lods_[i].cols) * lods_[i].rows * 8;
        if (bytes <= kKeepIndexBytes) source->keep(lods_[i].indexOffset, bytes);
    }
    source->keep(airportsOffset, airportsCount * kAirportSize);
    source->keep(placesOffset, placesCount * kPlaceSize);
    lodCount_ = lods;
    placesOffset_ = placesOffset;
    placesCount_ = placesCount;
    airportsOffset_ = airportsOffset;
    airportsCount_ = airportsCount;
    src_ = source;
    return true;
}

bool Basemap::detailed() const {
    for (int i = 0; i < lodCount_; ++i) {
        if (lods_[i].flags & kLodHasNames) return true;
    }
    return false;
}

Basemap::TileSpan Basemap::span(const Canvas& canvas, const View& view) const {
    const float mpp = view.metersPerPx();
    int li = lodCount_ - 1;
    for (int i = 0; i < lodCount_; ++i) {
        if (mpp >= float(lods_[i].minMetersPerPx)) {
            li = i;
            break;
        }
    }
    TileSpan s;
    s.lod = &lods_[li];
    s.ppLat = view.pxPerDegLat();
    s.ppLon = view.pxPerDegLon();
    const Lod& lod = *s.lod;
    const double td = lod.tileDeg;
    const int cx0 = canvas.clipX0(), cy0 = canvas.clipY0();
    const int cx1 = canvas.clipX1(), cy1 = canvas.clipY1();

    const double lonW = view.center.lon + (cx0 - view.cx) / s.ppLon;
    const double lonE = view.center.lon + (cx1 - view.cx) / s.ppLon;
    const double latN = view.center.lat - (cy0 - view.cy) / s.ppLat;
    const double latS = view.center.lat - (cy1 - view.cy) / s.ppLat;

    s.tyMin = int(std::floor((90.0 - latN) / td));
    s.tyMax = int(std::floor((90.0 - latS) / td));
    s.tyMin = std::max(0, std::min(int(lod.rows) - 1, s.tyMin));
    s.tyMax = std::max(0, std::min(int(lod.rows) - 1, s.tyMax));
    s.txMin = int(std::floor((lonW + 180.0) / td));
    s.txMax = int(std::floor((lonE + 180.0) / td));
    if (s.txMax - s.txMin >= lod.cols) s.txMax = s.txMin + lod.cols - 1;
    return s;
}

void Basemap::tileRect(const TileSpan& s, const View& view, int tx, int ty, float& x0, float& y0, float& x1,
                       float& y1) const {
    const double td = s.lod->tileDeg;
    const double north = 90.0 - ty * td;
    const double west = -180.0 + tx * td;  // not wrapped: stays continuous around the centre
    y0 = float(view.cy - (north - view.center.lat) * s.ppLat);
    y1 = float(view.cy - (north - td - view.center.lat) * s.ppLat);
    x0 = float(view.cx + (west - view.center.lon) * s.ppLon);
    x1 = float(view.cx + (west + td - view.center.lon) * s.ppLon);
}

void Basemap::render(Canvas& canvas, const View& view, const MapStyle& style) {
    const int cx0 = canvas.clipX0(), cy0 = canvas.clipY0();
    const int cx1 = canvas.clipX1(), cy1 = canvas.clipY1();
    canvas.fillRect(cx0, cy0, cx1 - cx0, cy1 - cy0, style.water);
    runways_.clear();
    if (!src_) return;

    const TileSpan s = span(canvas, view);
    const Lod& lod = *s.lod;
    for (int ty = s.tyMin; ty <= s.tyMax; ++ty) {
        for (int tx = s.txMin; tx <= s.txMax; ++tx) {
            float x0, y0, x1, y1;
            tileRect(s, view, tx, ty, x0, y0, x1, y1);
            const int wrapped = ((tx % lod.cols) + lod.cols) % lod.cols;
            renderTile(canvas, lod, wrapped, ty, x0, y0, x1, y1, style);
        }
    }
    if (style.shadeLand && hasRelief()) shadeLand(canvas, view, style);
    drawRunways(canvas, style);
}

bool Basemap::hasRelief() const {
    return relief_ && relief_->ok();
}

// The land, and the built-up land, take the light of the relief: once the
// tiles are drawn, every pixel still of their plain colour becomes that colour
// as the ground there is lit and, when asked, as high as it is. What is drawn
// over the land (roads, borders, an airport's ground) stays as it is.
void Basemap::shadeLand(Canvas& canvas, const View& view, const MapStyle& style) {
    const int x0 = canvas.clipX0(), y0 = canvas.clipY0();
    const int w = canvas.clipX1() - x0, h = canvas.clipY1() - y0;
    if (w <= 0 || h <= 0) return;
    shade_.resize(size_t(w) * size_t(h));
    if (!relief_->sample(view, x0, y0, w, h, shade_.data())) return;
    // The colour for each of the 16 heights and 16 shades (8: flat ground).
    Color land[256], urban[256];
    for (int high = 0; high < 16; ++high) {
        for (int s = 0; s < 16; ++s) {
            // In 256ths. Shadows darken more than light brightens: on a dark map light has little room.
            const int lit = s < 8 ? 256 - (8 - s) * 17 : 256 + (s - 8) * 20;
            auto shaded = [&](Color base) {
                if (style.tintLand) base = mix(base, style.landHigh, uint8_t(high * 11));
                const int r = std::min(255, ((base >> 11) * 255 / 31) * lit / 256);
                const int g = std::min(255, (((base >> 5) & 63) * 255 / 63) * lit / 256);
                const int b = std::min(255, ((base & 31) * 255 / 31) * lit / 256);
                return rgb(uint8_t(r), uint8_t(g), uint8_t(b));
            };
            land[high * 16 + s] = shaded(style.land);
            urban[high * 16 + s] = shaded(style.urban);
        }
    }
    const uint8_t* at = shade_.data();
    for (int y = 0; y < h; ++y) {
        Color* px = canvas.data() + (y0 + y) * canvas.width() + x0;
        for (int x = 0; x < w; ++x, ++px, ++at) {
            if (*px == style.land) *px = land[*at];
            else if (*px == style.urban) *px = urban[*at];
        }
    }
}

void Basemap::drawRunways(Canvas& canvas, const MapStyle& style) {
    // The dotted lines first, under every runway: at an airport with crossing
    // runways one's line passes over another.
    if (style.approachPx > 0) {
        constexpr float kFirstDot = 4, kDotEvery = 4;
        for (const Runway& r : runways_) {
            if (!r.isLong) continue;
            const float len = std::hypot(r.bx - r.ax, r.by - r.ay);
            if (len < 0.5f) continue;
            const float ux = (r.bx - r.ax) / len, uy = (r.by - r.ay) / len;
            for (float d = kFirstDot; d < style.approachPx; d += kDotEvery) {
                if (r.aIsEnd) canvas.pixel(int(std::lround(r.ax - ux * d)), int(std::lround(r.ay - uy * d)), style.approach);
                if (r.bIsEnd) canvas.pixel(int(std::lround(r.bx + ux * d)), int(std::lround(r.by + uy * d)), style.approach);
            }
        }
    }
    for (const Runway& r : runways_) canvas.line(r.ax, r.ay, r.bx, r.by, style.halo, r.width + 2);
    for (const Runway& r : runways_) canvas.line(r.ax, r.ay, r.bx, r.by, style.runway, r.width);
}

bool Basemap::runwayNear(int x, int y, float px) const {
    for (const Runway& r : runways_) {
        const float mx = (r.ax + r.bx) / 2 - float(x), my = (r.ay + r.by) / 2 - float(y);
        if (mx * mx + my * my <= px * px) return true;
    }
    return false;
}

void Basemap::renderTile(Canvas& canvas, const Lod& lod, int tx, int ty, float x0, float y0,
                         float x1, float y1, const MapStyle& style) {
    const uint8_t* e = src_->read(lod.indexOffset + (uint32_t(ty) * lod.cols + uint32_t(tx)) * 8, 8);
    if (!e) return;
    const uint32_t offset = rd32(e);
    const uint32_t lenFlags = rd32(e + 4);
    const uint32_t len = lenFlags & 0x7FFFFFFF;
    if (lenFlags & 0x80000000) fillRectF(canvas, x0, y0, x1, y1, style.land);
    if (!len) return;
    const uint8_t* p = src_->read(offset, len);
    if (!p) return;
    const uint8_t* end = p + len;

    const float kx = (x1 - x0) / 65535.0f, ky = (y1 - y0) / 65535.0f;
    auto px = [&](uint16_t u) { return u == 65535 ? x1 : x0 + float(u) * kx; };
    auto py = [&](uint16_t v) { return v == 65535 ? y1 : y0 + float(v) * ky; };

    uint8_t pending = 0;  // ring type accumulated in fill_
    auto flush = [&]() {
        if (!pending) return;
        Color c = style.land;
        if (pending == uint8_t(MapFeature::UrbanRing)) c = style.urban;
        else if (pending == uint8_t(MapFeature::ApronRing)) c = style.apron;
        else if (pending == uint8_t(MapFeature::TerminalRing)) c = style.terminal;
        else if (pending == uint8_t(MapFeature::LakeRing)) c = style.water;
        fill_.fill(canvas, c);
        pending = 0;
    };

    while (p + 4 <= end) {
        const uint8_t type = p[0], rank = p[1];
        const uint32_t n = rd16(p + 2);
        p += 4;
        if (p + n * 4 > end) break;
        const bool apron = type == uint8_t(MapFeature::ApronRing);
        const bool terminal = type == uint8_t(MapFeature::TerminalRing);
        const bool ring = type == uint8_t(MapFeature::LandRing) ||
                          type == uint8_t(MapFeature::UrbanRing) ||
                          type == uint8_t(MapFeature::LakeRing) || apron || terminal;
        if (ring) {
            // A terminal alone, at a scale that cannot show what is around it, is a speck: it comes with the taxiways.
            if ((type == uint8_t(MapFeature::UrbanRing) && !style.showUrban) || (apron && !style.showAprons) ||
                (terminal && !(style.showAprons && style.showTaxiways))) {
                p += n * 4;
                continue;
            }
            if (pending != type) flush();
            pending = type;
            for (uint32_t i = 0; i < n; ++i) {
                const float x = px(rd16(p + i * 4)), y = py(rd16(p + i * 4 + 2));
                if (i == 0) fill_.moveTo(x, y);
                else fill_.lineTo(x, y);
            }
            fill_.close();
        } else {
            flush();
            const bool river = type == uint8_t(MapFeature::RiverLine);
            const bool border = type == uint8_t(MapFeature::BorderLine);
            const bool road = type == uint8_t(MapFeature::RoadLine) && int(rank) <= style.maxRoadRank;
            const bool rail = type == uint8_t(MapFeature::RailLine) && style.showRail;
            const bool taxiway = type == uint8_t(MapFeature::TaxiwayLine) && style.showTaxiways;
            if ((river && style.showRivers) || border || road || rail || taxiway) {
                const Color c = taxiway ? style.taxiway : river ? style.river
                                : border ? style.border
                                : rail ? style.rail
                                : rank == 0 ? style.motorway : style.road;
                float lx = 0, ly = 0;
                for (uint32_t i = 0; i < n; ++i) {
                    const float x = px(rd16(p + i * 4)), y = py(rd16(p + i * 4 + 2));
                    if (i) canvas.line(lx, ly, x, y, c);
                    lx = x;
                    ly = y;
                }
            }
            if (type == uint8_t(MapFeature::RunwayLine) && n == 2 && int(rank & 3) <= style.maxRunwaySize &&
                runways_.size() < kMaxRunways) {
                Runway r;
                r.ax = px(rd16(p)), r.ay = py(rd16(p + 2));
                r.bx = px(rd16(p + 4)), r.by = py(rd16(p + 6));
                r.aIsEnd = rank & 0x40, r.bIsEnd = rank & 0x80;
                r.isLong = (rank & 3) == 0;
                r.width = style.runwayWidth;
                if (style.runwayMetersPerPx > 0) {
                    // A runway whose width the map does not know is taken as wide as most of its size are.
                    static const float kUsualMeters[] = {45, 30, 18, 18};
                    const int known = ((rank >> 2) & 15) * 5;
                    const float meters = known ? float(known) : kUsualMeters[rank & 3];
                    r.width = std::max(1, int(std::lround(meters / style.runwayMetersPerPx)));
                }
                // Only those in the picture, or whose dotted lines reach it.
                const float reach = style.approachPx + 4;
                if (std::max(r.ax, r.bx) >= float(canvas.clipX0()) - reach && std::min(r.ax, r.bx) <= float(canvas.clipX1()) + reach &&
                    std::max(r.ay, r.by) >= float(canvas.clipY0()) - reach && std::min(r.ay, r.by) <= float(canvas.clipY1()) + reach) {
                    runways_.push_back(r);
                }
            }
            // Names (drawn later, with the labels) and unknown feature types
            // are skipped: newer maps stay readable.
        }
        p += n * 4;
    }
    flush();
}

bool Basemap::labelAreaFree(int x0, int y0, int x1, int y1) const {
    for (const LabelBox& o : boxes_) {
        if (x0 < o.x1 && o.x0 < x1 && y0 < o.y1 && o.y0 < y1) return false;
    }
    return true;
}

bool Basemap::free(const LabelBox& b, const Canvas& canvas) const {
    if (b.x0 < canvas.clipX0() || b.x1 > canvas.clipX1() || b.y0 < canvas.clipY0() ||
        b.y1 > canvas.clipY1()) {
        return false;
    }
    for (const LabelBox& o : boxes_) {
        if (b.x0 < o.x1 && o.x0 < b.x1 && b.y0 < o.y1 && o.y0 < b.y1) return false;
    }
    return true;
}

// Places `text` next to the marker at (x, y): above if possible, otherwise
// below, to the right or to the left. Returns false when nothing fits.
bool Basemap::placeLabel(Canvas& canvas, int x, int y, const char* text, Color color, Color halo) {
    const int w = Canvas::textWidth(text);
    const LabelBox marker{x - 2, y - 2, x + 3, y + 3};
    if (!free(marker, canvas)) return false;
    // {left edge of the text, baseline}
    // The last two are for a long name near a side of the screen: above or
    // below, pushed inwards as far as it takes, while it still spans the marker.
    const int inX = std::max(canvas.clipX0() + 2, std::min(canvas.clipX1() - w - 2, x - w / 2));
    const bool spans = inX <= x && x <= inX + w;
    const int spots[6][2] = {{x - w / 2, y - 4}, {x - w / 2, y + 10}, {x + 5, y + 3},
                             {x - 4 - w, y + 3}, {inX, y - 4},        {inX, y + 10}};
    for (int i = 0; i < (spans ? 6 : 4); ++i) {
        const int* spot = spots[i];
        const LabelBox b{spot[0] - 1, spot[1] - 6, spot[0] + w + 1, spot[1] + 2};
        if (!free(b, canvas)) continue;
        boxes_.push_back(b);
        boxes_.push_back(marker);
        canvas.text(spot[0] + 1, spot[1] + 1, text, halo);
        canvas.text(spot[0], spot[1], text, color);
        return true;
    }
    return false;
}

// Keeps `list` sorted with the most important first; when it is full the
// least important falls off the end.
void Basemap::offer(Named* list, int& count, const Named& n) {
    if (count == kMaxNamed && n.rank >= list[count - 1].rank) return;
    int at = count < kMaxNamed ? count++ : kMaxNamed - 1;
    for (; at > 0 && list[at - 1].rank > n.rank; --at) list[at] = list[at - 1];
    list[at] = n;
}

// Gathers the towns and the airfields that the tiles under the view carry.
// The tiles were read a moment ago to draw the land, so a source with a cache
// is not asked for them twice.
void Basemap::collectNames(const Canvas& canvas, const View& view, const MapStyle& style) {
    townCount_ = fieldCount_ = 0;
    const TileSpan s = span(canvas, view);
    const Lod& lod = *s.lod;
    if (!(lod.flags & kLodHasNames)) return;
    for (int ty = s.tyMin; ty <= s.tyMax; ++ty) {
        for (int tx = s.txMin; tx <= s.txMax; ++tx) {
            float x0, y0, x1, y1;
            tileRect(s, view, tx, ty, x0, y0, x1, y1);
            const int wrapped = ((tx % lod.cols) + lod.cols) % lod.cols;
            const uint8_t* e = src_->read(lod.indexOffset + (uint32_t(ty) * lod.cols + uint32_t(wrapped)) * 8, 8);
            if (!e) continue;
            const uint32_t offset = rd32(e), len = rd32(e + 4) & 0x7FFFFFFF;
            if (!len) continue;
            const uint8_t* p = src_->read(offset, len);
            if (!p) continue;
            const uint8_t* end = p + len;
            const float kx = (x1 - x0) / 65535.0f, ky = (y1 - y0) / 65535.0f;
            while (p + 4 <= end) {
                const uint8_t type = p[0], rank = p[1];
                const uint32_t n = rd16(p + 2);
                p += 4;
                if (p + n * 4 > end) break;
                const bool town = type == uint8_t(MapFeature::TownName);
                const bool field = type == uint8_t(MapFeature::AirfieldCode) && int(rank) <= style.maxAirportRank;
                if ((town || field) && n >= 2) {
                    const float fx = x0 + float(rd16(p)) * kx, fy = y0 + float(rd16(p + 2)) * ky;
                    if (fx >= float(canvas.clipX0()) && fx < float(canvas.clipX1()) && fy >= float(canvas.clipY0()) &&
                        fy < float(canvas.clipY1())) {
                        Named name;
                        name.rank = rank;
                        name.x = int16_t(std::lround(fx));
                        name.y = int16_t(std::lround(fy));
                        pickName(p + 4, (n - 1) * 4, style.language, name.text, sizeof name.text);
                        if (!name.text[0]) {
                            // no name to write: nothing to show
                        } else if (town) {
                            offer(towns_, townCount_, name);
                        } else {
                            offer(fields_, fieldCount_, name);
                        }
                    }
                }
                p += n * 4;
            }
        }
    }
}

bool Basemap::placeAirport(Canvas& canvas, int x, int y, const char* code, const MapStyle& style) {
    if (!placeLabel(canvas, x, y, code, style.airport, style.halo)) return false;
    if (!(style.runwayMarksPx > 0 && runwayNear(x, y, style.runwayMarksPx))) canvas.fillRect(x - 1, y - 1, 3, 3, style.airport);
    return true;
}

bool Basemap::placeCity(Canvas& canvas, int x, int y, const char* name, const MapStyle& style) {
    if (!placeLabel(canvas, x, y, name, style.label, style.halo)) return false;
    canvas.fillRect(x, y, 2, 2, style.label);
    return true;
}

void Basemap::renderLabels(Canvas& canvas, const View& view, const MapStyle& style) {
    boxes_ = reserved_;
    if (!src_) return;
    collectNames(canvas, view, style);
    int airportRoom = kMaxAirportLabels, cityRoom = kMaxPlaceLabels;
    const Window window = around(canvas, view);
    auto airport = [&](const uint8_t* p) {
        int x, y;
        char code[5];
        return airportCode(p, code) && onScreen(canvas, view, recordPos(p), x, y) && placeAirport(canvas, x, y, code, style);
    };
    auto city = [&](const uint8_t* p) {
        int x, y;
        char name[23];
        pickName(p + kPlaceText, kPlaceSize - kPlaceText, style.language, name, sizeof name);
        return name[0] && onScreen(canvas, view, recordPos(p), x, y) && placeCity(canvas, x, y, name, style);
    };
    uint32_t nextAirport = 0, nextCity = 0;

    if (span(canvas, view).lod->flags & kLodHasNames) {
        // A level with its own names: the world's airports, the minor
        // airfields, then the towns, most important first. The towns are
        // ranked by population, on a scale of their own, and they include the
        // world's cities, which would otherwise be written twice.
        for (int rank = 0; rank <= style.maxAirportRank; ++rank) {
            nextAirport = walkRank(*src_, airportsOffset_, airportsCount_, kAirportSize, nextAirport, rank, window,
                                   airportRoom, airport);
        }
        for (int i = 0; i < fieldCount_ && airportRoom > 0; ++i) {
            if (placeAirport(canvas, fields_[i].x, fields_[i].y, fields_[i].text, style)) --airportRoom;
        }
        for (int i = 0; i < townCount_ && cityRoom > 0; ++i) {
            if (placeCity(canvas, towns_[i].x, towns_[i].y, towns_[i].text, style)) --cityRoom;
        }
        return;
    }

    // The world's cities and airports in one queue, most important first; a
    // city goes before an airport of the same rank, because its name says
    // more about where the view is than a code. Next to each other only one
    // fits, and from far away a city and its airport are next to each other.
    // Both lists are sorted by rank: the queue takes the cities of a rank,
    // then its airports, then the next rank, and ends past the ranks of this
    // zoom.
    const int lastRank = std::max(style.maxPlaceRank, style.maxAirportRank);
    for (int rank = 0; rank <= lastRank && (cityRoom > 0 || airportRoom > 0); ++rank) {
        if (rank <= style.maxPlaceRank) {
            nextCity = walkRank(*src_, placesOffset_, placesCount_, kPlaceSize, nextCity, rank, window, cityRoom, city);
        }
        if (rank <= style.maxAirportRank) {
            nextAirport = walkRank(*src_, airportsOffset_, airportsCount_, kAirportSize, nextAirport, rank, window,
                                   airportRoom, airport);
        }
    }
}

bool Basemap::nearestName(const Canvas& canvas, const View& view, const MapStyle& style, char* out, size_t cap) {
    if (!src_ || cap == 0) return false;
    int64_t best = -1;  // squared pixels from the middle
    auto offer = [&](int x, int y, const char* name) {
        const int64_t dx = x - view.cx, dy = y - view.cy;
        if (best >= 0 && dx * dx + dy * dy >= best) return;
        best = dx * dx + dy * dy;
        const size_t n = utf8Fit(name, std::strlen(name), cap - 1);
        std::memcpy(out, name, n);
        out[n] = 0;
    };
    collectNames(canvas, view, style);
    if (span(canvas, view).lod->flags & kLodHasNames) {  // the towns, as in renderLabels()
        for (int i = 0; i < townCount_; ++i) offer(towns_[i].x, towns_[i].y, towns_[i].text);
        return best >= 0;
    }
    const Window window = around(canvas, view);
    int room = std::numeric_limits<int>::max();  // every one is looked at: none is "placed"
    uint32_t next = 0;
    for (int rank = 0; rank <= style.maxPlaceRank; ++rank) {
        next = walkRank(*src_, placesOffset_, placesCount_, kPlaceSize, next, rank, window, room, [&](const uint8_t* p) {
            int x, y;
            char name[23];
            pickName(p + kPlaceText, kPlaceSize - kPlaceText, style.language, name, sizeof name);
            if (name[0] && onScreen(canvas, view, recordPos(p), x, y)) offer(x, y, name);
            return false;
        });
    }
    return best >= 0;
}

// Where `pos` falls on the screen, when it falls inside the clip rectangle.
bool Basemap::onScreen(const Canvas& canvas, const View& view, const LatLon& pos, int& x, int& y) {
    float fx, fy;
    view.toScreen(pos, fx, fy);
    if (!(fx >= float(canvas.clipX0()) && fx < float(canvas.clipX1()) && fy >= float(canvas.clipY0()) &&
          fy < float(canvas.clipY1()))) {
        return false;
    }
    x = int(std::lround(fx));
    y = int(std::lround(fy));
    return true;
}

// The IATA code of an airport's record, or the ICAO one for a field that has
// no other. False when it has neither.
bool Basemap::airportCode(const uint8_t* record, char* code) {
    std::memcpy(code, record + 9, 3);
    code[3] = code[4] = 0;
    if (!code[0]) std::memcpy(code, record + 12, 4);
    return code[0] != 0;
}

}  // namespace pr
