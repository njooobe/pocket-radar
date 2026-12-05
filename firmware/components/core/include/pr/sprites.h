// Anti-aliased aircraft icons, pre-rendered for a fixed set of headings.
#pragma once

#include <cstdint>

#include "pr/canvas.h"

namespace pr {

class PlaneSprites {
public:
    static constexpr int kHeadings = 24;  // one every 15 degrees
    static constexpr int kSize = 13;      // pixels per side; the aircraft is centred

    // `radius` is the distance in pixels from the centre to the nose (at most 5.5).
    explicit PlaneSprites(float radius);
    // Draws the icon centred on (x, y), pointing along `trackDeg`.
    void draw(Canvas& canvas, int x, int y, float trackDeg, Color body, Color halo) const;

private:
    uint8_t body_[kHeadings][kSize * kSize];
    uint8_t halo_[kHeadings][kSize * kSize];
};

}  // namespace pr
