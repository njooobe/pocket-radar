#include "pr/format.h"

#include <cmath>
#include <cstdio>

#include "pr/strings.h"

namespace pr {
namespace fmt {

void altitudeShort(const Aircraft& a, Units u, char* out, size_t cap) {
    if (a.onGround) {
        std::snprintf(out, cap, "%s", tr(Str::OnGround));
    } else if (u == Units::Metric) {
        std::snprintf(out, cap, "%ld M", std::lround(a.altFt * 0.3048));
    } else if (a.altFt >= 10000) {
        std::snprintf(out, cap, "FL%03ld", std::lround(a.altFt / 100.0));
    } else {
        std::snprintf(out, cap, "%ld FT", long(a.altFt));
    }
}

void altitudeLong(const Aircraft& a, Units u, char* out, size_t cap) {
    if (a.onGround) {
        std::snprintf(out, cap, "%s", tr(Str::OnGround));
    } else if (u == Units::Metric) {
        std::snprintf(out, cap, "%ld M", std::lround(a.altFt * 0.3048));
    } else {
        std::snprintf(out, cap, "%ld FT", long(a.altFt));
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
    if (u == Units::Metric) {
        std::snprintf(out, cap, "%+.1f M/S", a.vrateFpm * 0.00508);
    } else {
        // Rounded to 50 ft/min: the last digits of the raw value are noise.
        const long v = std::lround(a.vrateFpm / 50.0) * 50;
        std::snprintf(out, cap, "%+ld FT/MIN", v);
    }
}

void age(uint32_t seconds, char* out, size_t cap) {
    if (seconds < 120) std::snprintf(out, cap, "%s %u %s", tr(Str::DataAge), unsigned(seconds), tr(Str::AgeSecSuffix));
    else std::snprintf(out, cap, "%s %u %s", tr(Str::DataAge), unsigned(seconds / 60), tr(Str::AgeMinSuffix));
}

}  // namespace fmt
}  // namespace pr
