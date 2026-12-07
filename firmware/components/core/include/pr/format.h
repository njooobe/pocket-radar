// Text formatting of flight data in the user's units.
#pragma once

#include <cstddef>

#include "pr/settings.h"
#include "pr/traffic.h"

namespace pr {
namespace fmt {

// "FL214", "4200 FT", "1280 M" or the localized "on ground".
void altitudeShort(const Aircraft& a, Units u, char* out, size_t cap);
// "21400 FT" / "6520 M".
void altitudeLong(const Aircraft& a, Units u, char* out, size_t cap);
void speed(const Aircraft& a, Units u, char* out, size_t cap);
void distance(double km, Units u, char* out, size_t cap);
// Magnitude only ("1800 FT/MIN"): the caller labels it as climb or descent.
void verticalRate(const Aircraft& a, Units u, char* out, size_t cap);
// "3 MIN FA" style age, with the localized words.
void age(uint32_t seconds, char* out, size_t cap);
// The age alone, for where there is little room: "75 S", "10 MIN", "3 H".
void ageShort(uint32_t seconds, char* out, size_t cap);

}  // namespace fmt
}  // namespace pr
