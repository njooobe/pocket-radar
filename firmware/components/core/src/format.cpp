#include "pr/format.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "pr/strings.h"

namespace pr {
namespace fmt {

namespace {
// Pressure altitude can read slightly below zero near the ground: show zero.
double shownAltFt(const Aircraft& a) {
    return a.altFt < 0 ? 0 : a.altFt;
}
}  // namespace

void altitudeShort(const Aircraft& a, Units u, char* out, size_t cap) {
    const double alt = shownAltFt(a);
    if (a.onGround) {
        std::snprintf(out, cap, "%s", tr(Str::OnGround));
    } else if (u == Units::Metric) {
        std::snprintf(out, cap, "%ld M", std::lround(alt * 0.3048));
    } else if (alt >= 10000) {
        std::snprintf(out, cap, "FL%03ld", std::lround(alt / 100.0));
    } else {
        std::snprintf(out, cap, "%ld FT", long(alt));
    }
}

void altitudeLong(const Aircraft& a, Units u, char* out, size_t cap) {
    const double alt = shownAltFt(a);
    if (a.onGround) {
        std::snprintf(out, cap, "%s", tr(Str::OnGround));
    } else if (u == Units::Metric) {
        std::snprintf(out, cap, "%ld M", std::lround(alt * 0.3048));
    } else {
        std::snprintf(out, cap, "%ld FT", long(alt));
    }
}

void speed(const Aircraft& a, Units u, char* out, size_t cap) {
    if (u == Units::Metric) std::snprintf(out, cap, "%ld KM/H", std::lround(a.gsKt * kKmPerNm));
    else std::snprintf(out, cap, "%ld KT", std::lround(a.gsKt));
}

void distance(double km, Units u, char* out, size_t cap) {
    const char* unit = "KM";
    double v = km;
    if (u == Units::Nautical) {
        v = km / kKmPerNm;
        unit = "NM";
    }
    if (v < 10) std::snprintf(out, cap, "%.1f %s", v, unit);
    else std::snprintf(out, cap, "%ld %s", std::lround(v), unit);
}

void verticalRate(const Aircraft& a, Units u, char* out, size_t cap) {
    // No sign: the row label says whether it is a climb or a descent.
    const double rate = std::fabs(double(a.vrateFpm));
    if (u == Units::Metric) {
        std::snprintf(out, cap, "%.1f M/S", rate * 0.00508);
    } else {
        // Rounded to 50 ft/min: the last digits of the raw value are noise.
        std::snprintf(out, cap, "%ld FT/MIN", std::lround(rate / 50.0) * 50);
    }
}

void age(uint32_t seconds, char* out, size_t cap) {
    if (seconds < 120) std::snprintf(out, cap, "%s %u %s", tr(Str::DataAge), unsigned(seconds), tr(Str::AgeSecSuffix));
    else std::snprintf(out, cap, "%s %u %s", tr(Str::DataAge), unsigned(seconds / 60), tr(Str::AgeMinSuffix));
}

// The units are the same letters in every language of the interface.
void ageShort(uint32_t seconds, char* out, size_t cap) {
    if (seconds < 120) std::snprintf(out, cap, "%u S", unsigned(seconds));
    else if (seconds < 120 * 60) std::snprintf(out, cap, "%u MIN", unsigned(seconds / 60));
    else std::snprintf(out, cap, "%u H", unsigned(std::min<uint32_t>(seconds / 3600, 999)));
}

}  // namespace fmt
}  // namespace pr
