#include "pr/basemap.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pr {

namespace {

constexpr uint32_t kHeaderSize = 32;
constexpr uint32_t kLodEntrySize = 16;
constexpr uint32_t kPlaceSize = 32;
constexpr uint32_t kAirportSize = 16;
constexpr int kMaxAirportLabels = 6;
constexpr int kMaxPlaceLabels = 6;

inline uint16_t rd16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
inline uint32_t rd32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
inline int32_t rdi32(const uint8_t* p) { return int32_t(rd32(p)); }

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
    if (!h || std::memcmp(h, "PRBM", 4) != 0 || rd16(h + 4) != 1) return false;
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
        l.minMetersPerPx = rd32(e + 8);
        l.indexOffset = rd32(e + 12);
        if (l.tileDeg <= 0 || !l.cols || !l.rows) return false;
        if (uint64_t(l.indexOffset) + uint64_t(l.cols) * l.rows * 8 > fileSize) return false;
    }
    // What every redraw goes through: the tile indexes and the two lists of names.
    for (int i = 0; i < lods; ++i) source->keep(lods_[i].indexOffset, uint32_t(lods_[i].cols) * lods_[i].rows * 8);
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

void Basemap::render(Canvas& canvas, const View& view, const MapStyle& style) {
    const int cx0 = canvas.clipX0(), cy0 = canvas.clipY0();
    const int cx1 = canvas.clipX1(), cy1 = canvas.clipY1();
    canvas.fillRect(cx0, cy0, cx1 - cx0, cy1 - cy0, style.water);
    if (!src_) return;

    const float mpp = view.metersPerPx();
    int li = lodCount_ - 1;
    for (int i = 0; i < lodCount_; ++i) {
        if (mpp >= float(lods_[i].minMetersPerPx)) {
            li = i;
            break;
        }
    }
    const Lod& lod = lods_[li];
    const double ppLat = view.pxPerDegLat(), ppLon = view.pxPerDegLon();
    const double td = lod.tileDeg;

    const double lonW = view.center.lon + (cx0 - view.cx) / ppLon;
    const double lonE = view.center.lon + (cx1 - view.cx) / ppLon;
    const double latN = view.center.lat - (cy0 - view.cy) / ppLat;
    const double latS = view.center.lat - (cy1 - view.cy) / ppLat;

    int tyMin = int(std::floor((90.0 - latN) / td));
    int tyMax = int(std::floor((90.0 - latS) / td));
    tyMin = std::max(0, std::min(int(lod.rows) - 1, tyMin));
    tyMax = std::max(0, std::min(int(lod.rows) - 1, tyMax));
    const int txMin = int(std::floor((lonW + 180.0) / td));
    int txMax = int(std::floor((lonE + 180.0) / td));
    if (txMax - txMin >= lod.cols) txMax = txMin + lod.cols - 1;

    for (int ty = tyMin; ty <= tyMax; ++ty) {
        const double north = 90.0 - ty * td;
        const float y0 = float(view.cy - (north - view.center.lat) * ppLat);
        const float y1 = float(view.cy - (north - td - view.center.lat) * ppLat);
        for (int tx = txMin; tx <= txMax; ++tx) {
            const double west = -180.0 + tx * td;  // not wrapped: stays continuous around the centre
            const float x0 = float(view.cx + (west - view.center.lon) * ppLon);
            const float x1 = float(view.cx + (west + td - view.center.lon) * ppLon);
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
        const uint8_t type = p[0];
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
            if ((river && style.showRivers) || border) {
                const Color c = river ? style.river : style.border;
                float lx = 0, ly = 0;
                for (uint32_t i = 0; i < n; ++i) {
                    const float x = px(rd16(p + i * 4)), y = py(rd16(p + i * 4 + 2));
                    if (i) canvas.line(lx, ly, x, y, c);
                    lx = x;
                    ly = y;
                }
            }
            // Unknown feature types are skipped: newer maps stay readable.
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
    const int spots[4][2] = {{x - w / 2, y - 4}, {x - w / 2, y + 10}, {x + 5, y + 3}, {x - 4 - w, y + 3}};
    for (const auto& spot : spots) {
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

void Basemap::renderLabels(Canvas& canvas, const View& view, const MapStyle& style) {
    boxes_ = reserved_;
    if (!src_) return;
    const double ppLat = view.pxPerDegLat(), ppLon = view.pxPerDegLon();
    const double halfLat = (canvas.clipY1() - canvas.clipY0()) / ppLat;  // generous window
    const double halfLon = (canvas.clipX1() - canvas.clipX0()) / ppLon;
    constexpr uint32_t kChunk = 128;

    int shown = 0;
    for (uint32_t i = 0; i < airportsCount_ && shown < kMaxAirportLabels; i += kChunk) {
        const uint32_t n = std::min(kChunk, airportsCount_ - i);
        const uint8_t* p = src_->read(airportsOffset_ + i * kAirportSize, n * kAirportSize);
        if (!p) break;
        for (uint32_t k = 0; k < n && shown < kMaxAirportLabels; ++k, p += kAirportSize) {
            if (p[8] > style.maxAirportRank) continue;
            LatLon pos{rdi32(p) / 1e5, rdi32(p + 4) / 1e5};
            if (std::fabs(pos.lat - view.center.lat) > halfLat) continue;
            if (std::fabs(wrap180(pos.lon - view.center.lon)) > halfLon) continue;
            float fx, fy;
            view.toScreen(pos, fx, fy);
            const int x = int(std::lround(fx)), y = int(std::lround(fy));
            char code[4] = {char(p[9]), char(p[10]), char(p[11]), 0};
            if (!placeLabel(canvas, x, y, code, style.airport, style.halo)) continue;
            canvas.fillRect(x - 1, y - 1, 3, 3, style.airport);
            ++shown;
        }
    }

    shown = 0;
    for (uint32_t i = 0; i < placesCount_ && shown < kMaxPlaceLabels; i += kChunk) {
        const uint32_t n = std::min(kChunk, placesCount_ - i);
        const uint8_t* p = src_->read(placesOffset_ + i * kPlaceSize, n * kPlaceSize);
        if (!p) break;
        for (uint32_t k = 0; k < n && shown < kMaxPlaceLabels; ++k, p += kPlaceSize) {
            if (p[8] > style.maxPlaceRank) continue;
            LatLon pos{rdi32(p) / 1e5, rdi32(p + 4) / 1e5};
            if (std::fabs(pos.lat - view.center.lat) > halfLat) continue;
            if (std::fabs(wrap180(pos.lon - view.center.lon)) > halfLon) continue;
            float fx, fy;
            view.toScreen(pos, fx, fy);
            const int x = int(std::lround(fx)), y = int(std::lround(fy));
            char name[23];
            std::memcpy(name, p + 10, 22);
            name[22] = 0;
            if (!placeLabel(canvas, x, y, name, style.label, style.halo)) continue;
            canvas.pixel(x, y, style.label);
            canvas.pixel(x + 1, y, style.label);
            canvas.pixel(x, y + 1, style.label);
            canvas.pixel(x + 1, y + 1, style.label);
            ++shown;
        }
    }
}

}  // namespace pr
