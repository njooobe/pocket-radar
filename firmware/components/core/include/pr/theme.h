// Colours and layout constants of the 128x160 interface.
#pragma once

#include "pr/canvas.h"

namespace pr {
namespace theme {

constexpr int kBarH = 11;    // status bar height
constexpr int kMapCy = 86;   // screen row of the map centre
constexpr int kStripH = 26;  // info strip shown under a selected aircraft
constexpr int kNoticeH = 13; // the line under the status bar that says there is no connection

constexpr Color kBar = hex(0x0A1319);
constexpr Color kPanel = hex(0x111D25);
constexpr Color kRule = hex(0x22313B);
constexpr Color kText = hex(0xE3ECF1);
constexpr Color kDim = hex(0x8194A0);
constexpr Color kWhite = hex(0xFFFFFF);
constexpr Color kAmber = hex(0xFFC233);
constexpr Color kAmberInk = hex(0x1B1400);  // text on amber
constexpr Color kGround = hex(0xA39A7C);    // aircraft on the ground
constexpr Color kYou = hex(0x5CD0E6);       // centre marker, phone link
constexpr Color kWifi = hex(0x6FE0B0);
constexpr Color kWarn = hex(0xFF8A66);

}  // namespace theme
}  // namespace pr
