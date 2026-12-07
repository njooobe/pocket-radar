// Geography helpers and the map projection.
#pragma once

#include <cstdint>

namespace pr {

constexpr double kKmPerDeg = 111.195;  // mean Earth radius 6371 km
constexpr double kKmPerNm = 1.852;
constexpr double kPi = 3.14159265358979323846;

struct LatLon {
    double lat = 0;
    double lon = 0;
};

double wrap180(double degrees);
double distanceKm(const LatLon& a, const LatLon& b);
// The direction in which `b` is from `a`, clockwise from north, 0-360.
double bearingDeg(const LatLon& a, const LatLon& b);
// Moves `p` by `km` along `trackDeg` (clockwise from north).
LatLon advance(const LatLon& p, double trackDeg, double km);
// Can an aircraft seen at `aircraft` be flying from `origin` to `dest`? The
// route databases are keyed by callsign and sometimes hold an old route: one
// that would need a long detour through the aircraft's position is rejected.
bool routePlausible(const LatLon& origin, const LatLon& dest, const LatLon& aircraft);

// Local equirectangular projection centred on a point. It is linear in both
// axes, which keeps tile rendering cheap, and is accurate enough for the
// 25..800 km wide views this device shows.
struct View {
    LatLon center;
    float widthKm = 200;  // ground distance covered by the screen width
    int screenW = 128;
    int cx = 64;  // screen position of `center`
    int cy = 86;

    float pxPerKm() const { return float(screenW) / widthKm; }
    float pxPerDegLat() const { return pxPerKm() * float(kKmPerDeg); }
    float pxPerDegLon() const;
    float metersPerPx() const { return widthKm * 1000.0f / float(screenW); }

    void toScreen(const LatLon& p, float& x, float& y) const;
    LatLon toGeo(float x, float y) const;
};

}  // namespace pr
