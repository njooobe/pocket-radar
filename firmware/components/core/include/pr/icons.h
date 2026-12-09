// The pictures of the route alerts: a small fixed set, drawn in two colours.
#pragma once

#include "pr/canvas.h"
#include "pr/route_alerts.h"

namespace pr {

constexpr int kAlertIconSize = 16;  // pixels per side before scaling

// Draws `icon` with its top-left corner at (x, y), each pixel `scale` wide.
// `main` is the picture, `second` its lighter parts (a fly's wings).
void drawAlertIcon(Canvas& c, int x, int y, AlertIcon icon, int scale, Color main, Color second);

}  // namespace pr
