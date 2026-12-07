#include "pr/geo.h"

#include <algorithm>
#include <cmath>

namespace pr {

namespace {
constexpr double kDeg2Rad = kPi / 180.0;
double clampLat(double lat) { return std::max(-85.0, std::min(85.0, lat)); }
}  // namespace

double wrap180(double d) {
    if (d >= -180.0 && d <= 180.0) return d;  // the usual case, exact
    if (!std::isfinite(d)) return 0;
    d = std::fmod(d, 360.0);  // never loops, whatever the input
    if (d > 180.0) d -= 360.0;
    else if (d < -180.0) d += 360.0;
    return d;
}

double distanceKm(const LatLon& a, const LatLon& b) {
    const double la = a.lat * kDeg2Rad, lb = b.lat * kDeg2Rad;
    const double dlat = lb - la, dlon = wrap180(b.lon - a.lon) * kDeg2Rad;
    const double s1 = std::sin(dlat / 2), s2 = std::sin(dlon / 2);
    const double h = s1 * s1 + std::cos(la) * std::cos(lb) * s2 * s2;
    return 2.0 * 6371.0 * std::asin(std::min(1.0, std::sqrt(h)));
}

double bearingDeg(const LatLon& a, const LatLon& b) {
    const double la = a.lat * kDeg2Rad, lb = b.lat * kDeg2Rad, dlon = wrap180(b.lon - a.lon) * kDeg2Rad;
    const double y = std::sin(dlon) * std::cos(lb);
    const double x = std::cos(la) * std::sin(lb) - std::sin(la) * std::cos(lb) * std::cos(dlon);
    const double deg = std::atan2(y, x) / kDeg2Rad;
    return deg < 0 ? deg + 360.0 : deg;
}

bool routePlausible(const LatLon& origin, const LatLon& dest, const LatLon& aircraft) {
    const double direct = distanceKm(origin, dest);
    const double via = distanceKm(origin, aircraft) + distanceKm(aircraft, dest);
    // Real flights do not follow the great circle exactly (airways, weather,
    // closed airspace, holding near the airport): allow a quarter more plus 400 km.
    return via <= direct * 1.25 + 400.0;
}

LatLon advance(const LatLon& p, double trackDeg, double km) {
    const double t = trackDeg * kDeg2Rad;
    LatLon r;
    r.lat = p.lat + km * std::cos(t) / kKmPerDeg;
    const double c = std::cos(clampLat(p.lat) * kDeg2Rad);
    r.lon = wrap180(p.lon + km * std::sin(t) / (kKmPerDeg * c));
    r.lat = std::max(-90.0, std::min(90.0, r.lat));
    return r;
}

float View::pxPerDegLon() const {
    return pxPerDegLat() * float(std::cos(clampLat(center.lat) * kDeg2Rad));
}

void View::toScreen(const LatLon& p, float& x, float& y) const {
    x = float(cx) + float(wrap180(p.lon - center.lon)) * pxPerDegLon();
    y = float(cy) - float(p.lat - center.lat) * pxPerDegLat();
}

LatLon View::toGeo(float x, float y) const {
    LatLon r;
    r.lon = wrap180(center.lon + double(x - float(cx)) / pxPerDegLon());
    r.lat = center.lat - double(y - float(cy)) / pxPerDegLat();
    return r;
}

}  // namespace pr
