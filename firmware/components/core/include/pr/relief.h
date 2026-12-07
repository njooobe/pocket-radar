// The shape of the land: for every cell of a grid of the world, how much the
// light from the north-west brightens or darkens the ground there, and how
// high it is. The map colours its land with it. The file (.prrel) is described
// in tools/relief/FORMAT.md.
#pragma once

#include <cstdint>
#include <memory>

#include "pr/basemap.h"
#include "pr/geo.h"
#include "pr/inflate.h"

namespace pr {

constexpr uint16_t kReliefFormatVersion = 1;  // the one this reader reads

class Relief {
public:
    // False when the source is not a relief this code reads, or there is no
    // memory for it. The source must outlive the relief, or its close().
    bool open(MapSource* source);
    void close();
    bool ok() const { return src_ != nullptr; }

    // For each pixel of the w x h rectangle of the screen that starts at
    // (x0, y0), by rows: the height (0-15) * 16 + the shade (0 darkest, 8
    // flat, 15 lightest), between the cells around the pixel. False when the
    // file gave nothing (a read failed, a tile is damaged): `out` is then not
    // to be used.
    bool sample(const View& view, int x0, int y0, int w, int h, uint8_t* out);

    int levelUsed() const { return used_; }             // by the latest sample(): cells to a degree
    uint32_t tilesRead() const { return tilesRead_; }   // tiles inflated since open()

private:
    struct Level {
        uint16_t perDeg;       // cells to a degree
        uint32_t cols, rows;   // tiles across and down: the whole world
        uint32_t index;        // where its index is in the file
    };
    static constexpr int kMaxLevels = 6;
    // The cells of one view. The level is chosen so that a cell is about a
    // pixel and a half: a screen is some 8 000 of them, more where the
    // meridians crowd together.
    static constexpr long kMaxWindow = 80 * 1024;

    MapSource* src_ = nullptr;
    Level levels_[kMaxLevels];
    int levelCount_ = 0;
    int tileCells_ = 0;  // along a tile's side
    int used_ = 0;
    uint32_t tilesRead_ = 0;
    std::unique_ptr<uint8_t[]> window_, tile_;
    std::unique_ptr<Inflater> inflater_;
};

}  // namespace pr
