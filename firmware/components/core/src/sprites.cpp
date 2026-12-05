#include "pr/sprites.h"

#include <algorithm>
#include <cmath>

#include "pr/geo.h"

namespace pr {

namespace {

// Airliner seen from above, nose up, in a -1..1 box.
const float kShape[][2] = {
    {0.00f, -1.00f}, {0.16f, -0.70f}, {0.16f, -0.16f}, {1.00f, 0.30f},  {1.00f, 0.50f},
    {0.16f, 0.26f},  {0.16f, 0.66f},  {0.46f, 0.90f},  {0.46f, 1.00f},  {0.00f, 0.88f},
    {-0.46f, 1.00f}, {-0.46f, 0.90f}, {-0.16f, 0.66f}, {-0.16f, 0.26f}, {-1.00f, 0.50f},
    {-1.00f, 0.30f}, {-0.16f, -0.16f}, {-0.16f, -0.70f},
};
constexpr int kShapeN = sizeof(kShape) / sizeof(kShape[0]);
constexpr int kSub = 4;          // 4x4 samples per pixel

bool inside(float x, float y) {
    bool in = false;
    for (int i = 0, j = kShapeN - 1; i < kShapeN; j = i++) {
        const float xi = kShape[i][0], yi = kShape[i][1];
        const float xj = kShape[j][0], yj = kShape[j][1];
        if ((yi > y) != (yj > y) && x < (xj - xi) * (y - yi) / (yj - yi) + xi) in = !in;
    }
    return in;
}

}  // namespace

PlaneSprites::PlaneSprites(float radius) {
    const float centre = kSize / 2.0f;
    for (int h = 0; h < kHeadings; ++h) {
        const float a = float(h * (360.0 / kHeadings) * kPi / 180.0);
        const float ca = std::cos(a), sa = std::sin(a);
        uint8_t* body = body_[h];
        for (int py = 0; py < kSize; ++py) {
            for (int px = 0; px < kSize; ++px) {
                int hits = 0;
                for (int sy = 0; sy < kSub; ++sy) {
                    for (int sx = 0; sx < kSub; ++sx) {
                        const float dx = px + (sx + 0.5f) / kSub - centre;
                        const float dy = py + (sy + 0.5f) / kSub - centre;
                        // undo the heading rotation, then scale into shape space
                        const float ux = (dx * ca + dy * sa) / radius;
                        const float uy = (-dx * sa + dy * ca) / radius;
                        if (inside(ux, uy)) ++hits;
                    }
                }
                body[py * kSize + px] = uint8_t(std::min(255, hits * 255 / (kSub * kSub) * 3 / 2));
            }
        }
        uint8_t* halo = halo_[h];
        for (int py = 0; py < kSize; ++py) {
            for (int px = 0; px < kSize; ++px) {
                int best = 0;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int x = px + dx, y = py + dy;
                        if (x < 0 || y < 0 || x >= kSize || y >= kSize) continue;
                        best = std::max(best, int(body[y * kSize + x]));
                    }
                }
                halo[py * kSize + px] = uint8_t(std::min(255, best * 2));
            }
        }
    }
}

void PlaneSprites::draw(Canvas& canvas, int x, int y, float trackDeg, Color body, Color halo) const {
    int h = int(std::lround(trackDeg / (360.0f / kHeadings)));
    h = ((h % kHeadings) + kHeadings) % kHeadings;
    const int left = x - kSize / 2, top = y - kSize / 2;
    canvas.mask(left, top, halo_[h], kSize, kSize, halo);
    canvas.mask(left, top, body_[h], kSize, kSize, body);
}

}  // namespace pr
