#include "pr/basemap.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pr {

namespace {

constexpr uint16_t kVersion = 2;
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
    if (!h || std::memcmp(h, "PRBM", 4) != 0 || rd16(h + 4) != kVersion) return false;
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
        else if (pending == uint8_t(MapFeature::LakeRing)) c = style.water;
        fill_.fill(canvas, c);
        pending = 0;
    };

    while (p + 4 <= end) {
        const uint8_t type = p[0], rank = p[1];
        const uint32_t n = rd16(p + 2);
        p += 4;
        if (p + n * 4 > end) break;
        const bool ring = type == uint8_t(MapFeature::LandRing) ||
                          type == uint8_t(MapFeature::UrbanRing) ||
                          type == uint8_t(MapFeature::LakeRing);
        if (ring) {
            if (type == uint8_t(MapFeature::UrbanRing) && !style.showUrban) {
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
            if ((river && style.showRivers) || border || road || rail) {
                const Color c = river ? style.river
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

void Basemap::renderLabels(Canvas& canvas, const View& view, const MapStyle& style) {
    boxes_ = reserved_;
    if (!src_) return;
    const double ppLat = view.pxPerDegLat(), ppLon = view.pxPerDegLon();
    const double halfLat = (canvas.clipY1() - canvas.clipY0()) / ppLat;  // generous window
    const double halfLon = (canvas.clipX1() - canvas.clipX0()) / ppLon;
    constexpr uint32_t kChunk = 128;

    // Both lists are sorted by rank: past the ranks of this zoom nothing is left.
    int shown = 0;
    bool more = true;
    for (uint32_t i = 0; i < airportsCount_ && shown < kMaxAirportLabels && more; i += kChunk) {
        const uint32_t n = std::min(kChunk, airportsCount_ - i);
        const uint8_t* p = src_->read(airportsOffset_ + i * kAirportSize, n * kAirportSize);
        if (!p) break;
        for (uint32_t k = 0; k < n && shown < kMaxAirportLabels; ++k, p += kAirportSize) {
            if (p[8] > style.maxAirportRank) {
                more = false;
                break;
            }
            LatLon pos{rdi32(p) / 1e5, rdi32(p + 4) / 1e5};
            if (std::fabs(pos.lat - view.center.lat) > halfLat) continue;
            if (std::fabs(wrap180(pos.lon - view.center.lon)) > halfLon) continue;
            float fx, fy;
            view.toScreen(pos, fx, fy);
            const int x = int(std::lround(fx)), y = int(std::lround(fy));
            // The IATA code, or the ICAO one for a field that has no other.
            char code[5] = {char(p[9]), char(p[10]), char(p[11]), 0, 0};
            if (!code[0]) std::memcpy(code, p + 12, 4);
            if (!code[0] || !placeLabel(canvas, x, y, code, style.airport, style.halo)) continue;
            canvas.fillRect(x - 1, y - 1, 3, 3, style.airport);
            ++shown;
        }
    }

    // A level with its own names: the minor airfields, then the towns, most
    // important first. The world's list of cities is not used here: its
    // cities are among the towns, and would be written twice.
    collectNames(canvas, view, style);
    const bool ownNames = (span(canvas, view).lod->flags & kLodHasNames) != 0;
    for (int i = 0; i < fieldCount_ && shown < kMaxAirportLabels; ++i) {
        const Named& f = fields_[i];
        if (!placeLabel(canvas, f.x, f.y, f.text, style.airport, style.halo)) continue;
        canvas.fillRect(f.x - 1, f.y - 1, 3, 3, style.airport);
        ++shown;
    }
    shown = 0;
    auto dot = [&](int x, int y) {
        canvas.pixel(x, y, style.label);
        canvas.pixel(x + 1, y, style.label);
        canvas.pixel(x, y + 1, style.label);
        canvas.pixel(x + 1, y + 1, style.label);
    };
    for (int i = 0; i < townCount_ && shown < kMaxPlaceLabels; ++i) {
        const Named& t = towns_[i];
        if (!placeLabel(canvas, t.x, t.y, t.text, style.label, style.halo)) continue;
        dot(t.x, t.y);
        ++shown;
    }
    if (ownNames) return;

    more = true;
    for (uint32_t i = 0; i < placesCount_ && shown < kMaxPlaceLabels && more; i += kChunk) {
        const uint32_t n = std::min(kChunk, placesCount_ - i);
        const uint8_t* p = src_->read(placesOffset_ + i * kPlaceSize, n * kPlaceSize);
        if (!p) break;
        for (uint32_t k = 0; k < n && shown < kMaxPlaceLabels; ++k, p += kPlaceSize) {
            if (p[8] > style.maxPlaceRank) {
                more = false;
                break;
            }
            LatLon pos{rdi32(p) / 1e5, rdi32(p + 4) / 1e5};
            if (std::fabs(pos.lat - view.center.lat) > halfLat) continue;
            if (std::fabs(wrap180(pos.lon - view.center.lon)) > halfLon) continue;
            float fx, fy;
            view.toScreen(pos, fx, fy);
            const int x = int(std::lround(fx)), y = int(std::lround(fy));
            char name[23];
            pickName(p + kPlaceText, kPlaceSize - kPlaceText, style.language, name, sizeof name);
            if (!name[0] || !placeLabel(canvas, x, y, name, style.label, style.halo)) continue;
            dot(x, y);
            ++shown;
        }
    }
}

}  // namespace pr
