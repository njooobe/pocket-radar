#include "pr/relief.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

namespace pr {
namespace {

uint16_t rd16(const uint8_t* p) {
    return uint16_t(p[0] | p[1] << 8);
}
uint32_t rd32(const uint8_t* p) {
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}

constexpr uint32_t kHeaderBytes = 12, kLevelBytes = 16, kIndexBytes = 6;
// A cell more than the view needs on each side: where a pixel falls between
// cells is worked out twice, and the two must be free to differ by a hair.
constexpr long kMargin = 1;
// With cells no larger than this many pixels the land looks as sharp as the
// display can show it; a finer level would cost more tiles for nothing.
constexpr double kPixelsPerCell = 1.6;

}  // namespace

void Relief::close() {
    src_ = nullptr;
    levelCount_ = 0;
    window_.reset();
    tile_.reset();
    inflater_.reset();
}

bool Relief::open(MapSource* source) {
    close();
    if (!source) return false;
    const uint8_t* h = source->read(0, kHeaderBytes);
    if (!h || std::memcmp(h, "PRRL", 4) != 0 || rd16(h + 4) != kReliefFormatVersion) return false;
    const int n = rd16(h + 6);
    const int cells = rd16(h + 8);
    if (n < 1 || n > kMaxLevels || cells < 8 || cells > 128) return false;
    const uint8_t* l = source->read(kHeaderBytes, uint32_t(n) * kLevelBytes);
    if (!l) return false;
    for (int i = 0; i < n; ++i, l += kLevelBytes) {
        Level& lv = levels_[i];
        lv = {rd16(l), rd32(l + 4), rd32(l + 8), rd32(l + 12)};
        // The whole world, in whole tiles, each level finer than the one before;
        // and its index inside the file.
        if (!lv.perDeg || uint64_t(lv.cols) * cells != 360u * lv.perDeg || uint64_t(lv.rows) * cells != 180u * lv.perDeg) return false;
        if (i > 0 && lv.perDeg <= levels_[i - 1].perDeg) return false;
        if (uint64_t(lv.index) + uint64_t(lv.cols) * lv.rows * kIndexBytes > source->size()) return false;
    }
    window_.reset(new (std::nothrow) uint8_t[size_t(kMaxWindow)]);
    tile_.reset(new (std::nothrow) uint8_t[size_t(cells) * cells]);
    inflater_.reset(new (std::nothrow) Inflater);
    if (!window_ || !tile_ || !inflater_) {
        close();
        return false;
    }
    tileCells_ = cells;
    levelCount_ = n;
    src_ = source;
    return true;
}

bool Relief::sample(const View& view, int x0, int y0, int w, int h, uint8_t* out) {
    if (!ok() || w <= 0 || h <= 0) return false;
    const double ppLat = view.pxPerDegLat(), ppLon = view.pxPerDegLon();
    if (!(ppLat > 0) || !(ppLon > 0)) return false;
    // The coarsest level whose cells are small enough, or the finest there is.
    int pick = levelCount_ - 1;
    for (int i = 0; i < levelCount_; ++i) {
        if (ppLat / levels_[i].perDeg <= kPixelsPerCell) {
            pick = i;
            break;
        }
    }
    // ... and, far north or south, a coarser one that fits the room: there a
    // degree of longitude is few pixels, and a view is many cells across.
    double r0 = 0, c0 = 0, perRow = 0, perCol = 0;
    long rowA = 0, colA = 0, rows = 0, cols = 0;
    for (;; --pick) {
        const Level& lv = levels_[pick];
        perRow = lv.perDeg / ppLat;  // cells to a pixel
        perCol = lv.perDeg / ppLon;
        // Where the first pixel is among the centres of the cells.
        r0 = (90.0 - (view.center.lat - (y0 - view.cy) / ppLat)) * lv.perDeg - 0.5;
        c0 = ((view.center.lon + (x0 - view.cx) / ppLon) + 180.0) * lv.perDeg - 0.5;
        rowA = long(std::floor(r0)) - kMargin;
        colA = long(std::floor(c0)) - kMargin;
        rows = long(std::floor(r0 + perRow * (h - 1))) - rowA + 2 + kMargin;
        cols = long(std::floor(c0 + perCol * (w - 1))) - colA + 2 + kMargin;
        if (rows * cols <= kMaxWindow || pick == 0) break;
    }
    if (rows <= 0 || cols <= 0 || rows * cols > kMaxWindow) return false;
    const Level& lv = levels_[pick];
    used_ = lv.perDeg;
    std::memset(window_.get(), 0, size_t(rows * cols));  // past the poles, and where a tile is nothing: flat

    // The tiles the window touches, each inflated once and its part copied.
    // Across the 180th meridian the tiles go round.
    const long T = tileCells_, tileBytes = T * T;
    const long tyA = std::max(0L, long(std::floor(double(rowA) / T)));
    const long tyB = std::min(long(lv.rows) - 1, long(std::floor(double(rowA + rows - 1) / T)));
    const long txA = long(std::floor(double(colA) / T)), txB = long(std::floor(double(colA + cols - 1) / T));
    for (long ty = tyA; ty <= tyB; ++ty) {
        for (long tx = txA; tx <= txB; ++tx) {
            const long wrapped = ((tx % long(lv.cols)) + long(lv.cols)) % long(lv.cols);
            const uint8_t* e = src_->read(lv.index + uint32_t(ty * long(lv.cols) + wrapped) * kIndexBytes, kIndexBytes);
            if (!e) return false;
            const uint32_t at = rd32(e), len = rd16(e + 4);
            if (!len) continue;
            const uint8_t* z = src_->read(at, len);
            if (!z || inflater_->run(z, len, tile_.get(), size_t(tileBytes)) != tileBytes) return false;
            ++tilesRead_;
            const long ra = std::max(rowA, ty * T), rb = std::min(rowA + rows, (ty + 1) * T);
            const long ca = std::max(colA, tx * T), cb = std::min(colA + cols, (tx + 1) * T);
            for (long r = ra; r < rb; ++r) {
                std::memcpy(&window_[size_t((r - rowA) * cols + (ca - colA))], &tile_[size_t((r - ty * T) * T + (ca - tx * T))],
                            size_t(cb - ca));
            }
        }
    }

    // Between the four cells around each pixel, in sixteenths. Along a row the
    // cell changes by the same fraction at every pixel: counted in 65536ths.
    const int64_t colStep = int64_t(std::llround(perCol * 65536.0));
    const int64_t colStart = int64_t(std::llround((c0 - double(colA)) * 65536.0));
    for (int y = 0; y < h; ++y) {
        const double fr = r0 + perRow * y - double(rowA);
        const long r = std::min(long(fr), rows - 2);
        const int wy = int((fr - double(r)) * 16.0) & 15;
        const uint8_t* a = &window_[size_t(r * cols)];
        const uint8_t* b = a + cols;
        int64_t fc = colStart;
        for (int x = 0; x < w; ++x, fc += colStep) {
            const long c = std::min(long(fc >> 16), cols - 2);
            const int wx = int(fc >> 12) & 15;
            const uint8_t p[4] = {a[c], a[c + 1], b[c], b[c + 1]};
            // A cell has its shade as a signed number in its low half (-8 to
            // 7): with the top bit of that turned, 0 to 15 from dark to light.
            if (p[0] == p[1] && p[0] == p[2] && p[0] == p[3]) {  // most of the world: flat, or all alike
                *out++ = uint8_t(p[0] ^ 8);
                continue;
            }
            const int wgt[4] = {(16 - wx) * (16 - wy), wx * (16 - wy), (16 - wx) * wy, wx * wy};
            int shade = 0, high = 0;
            for (int i = 0; i < 4; ++i) {
                shade += ((p[i] ^ 8) & 15) * wgt[i];
                high += (p[i] >> 4) * wgt[i];
            }
            *out++ = uint8_t(((high + 128) >> 8) << 4 | ((shade + 128) >> 8));
        }
    }
    return true;
}

}  // namespace pr
