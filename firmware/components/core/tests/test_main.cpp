// Unit tests for the portable core. No framework: each CHECK prints on failure
// and the process exit code says whether everything passed.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "pr/adsb_json.h"
#include "pr/basemap.h"
#include "pr/canvas.h"
#include "pr/data_list.h"
#include "pr/file_receiver.h"
#include "pr/format.h"
#include "pr/geo.h"
#include "pr/gzip.h"
#include "pr/inflate.h"
#include "pr/keys.h"
#include "pr/phone_link.h"
#include "pr/protocol.h"
#include "pr/providers.h"
#include "pr/relief.h"
#include "pr/route_alerts.h"
#include "pr/settings.h"
#include "pr/strings.h"
#include "pr/theme.h"
#include "pr/traffic.h"
#include "pr/ui.h"

#include "inflate_vectors.h"

using namespace pr;

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond)                                                         \
    do {                                                                    \
        ++g_checks;                                                         \
        if (!(cond)) {                                                      \
            ++g_failures;                                                   \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);     \
        }                                                                   \
    } while (0)

#define CHECK_NEAR(a, b, eps) CHECK(std::fabs(double(a) - double(b)) <= (eps))

// ------------------------------------------------------------------ geo ------

static void testGeo() {
    const LatLon rome{41.9028, 12.4964}, milan{45.4642, 9.19};
    CHECK_NEAR(distanceKm(rome, milan), 477, 3);
    CHECK_NEAR(wrap180(190), -170, 1e-9);
    CHECK_NEAR(wrap180(-190), 170, 1e-9);
    CHECK_NEAR(wrap180(180), 180, 0);
    CHECK_NEAR(wrap180(725), 5, 1e-9);
    CHECK(std::fabs(wrap180(1e300)) <= 180);   // used to loop forever
    CHECK(std::fabs(wrap180(-1e30)) <= 180);
    CHECK(wrap180(std::nan("")) == 0);

    CHECK_NEAR(bearingDeg(rome, milan), 327, 1);  // north-west
    CHECK_NEAR(bearingDeg(rome, advance(rome, 90, 50)), 90, 0.5);
    CHECK_NEAR(bearingDeg(rome, advance(rome, 180, 50)), 180, 1e-6);
    CHECK_NEAR(bearingDeg(rome, advance(rome, 270, 50)), 270, 0.5);
    CHECK_NEAR(bearingDeg({0, 179.5}, {0, -179.5}), 90, 1e-6);  // across the date line
    CHECK(bearingDeg(rome, rome) >= 0 && bearingDeg(rome, rome) < 360);

    // One hour at 480 kt due east is 480 NM.
    const LatLon moved = advance(rome, 90, 480 * kKmPerNm);
    CHECK_NEAR(distanceKm(rome, moved), 480 * kKmPerNm, 12);
    CHECK_NEAR(moved.lat, rome.lat, 1e-6);

    View v;
    v.center = rome;
    v.widthKm = 128;  // 1 px per km
    float x, y;
    v.toScreen(rome, x, y);
    CHECK_NEAR(x, v.cx, 1e-3);
    CHECK_NEAR(y, v.cy, 1e-3);
    v.toScreen(advance(rome, 0, 10), x, y);  // 10 km north = 10 px up
    CHECK_NEAR(y, v.cy - 10, 0.05);
    const LatLon back = v.toGeo(v.cx + 20, v.cy - 30);
    v.toScreen(back, x, y);
    CHECK_NEAR(x, v.cx + 20, 0.01);
    CHECK_NEAR(y, v.cy - 30, 0.01);
}

// --------------------------------------------------------------- canvas ------

static void testCanvas() {
    std::vector<Color> px(32 * 32, 0);
    Canvas c(px.data(), 32, 32);
    const Color red = rgb(255, 0, 0);
    CHECK(red == 0xF800);
    CHECK(mix(0x0000, 0xFFFF, 255) == 0xFFFF);
    CHECK(mix(0x1234, 0xFFFF, 0) == 0x1234);

    c.fillRect(-5, -5, 10, 10, red);  // clipped, must not crash
    CHECK(px[0] == red && px[4 * 32 + 4] == red && px[5 * 32 + 5] == 0);

    // A square filled as a polygon covers exactly the pixels whose centres are inside.
    c.clear(0);
    PolyFill f;
    f.moveTo(10, 10);
    f.lineTo(20, 10);
    f.lineTo(20, 20);
    f.lineTo(10, 20);
    f.close();
    f.fill(c, red);
    int filled = 0;
    for (Color p : px) filled += p == red;
    CHECK(filled == 100);
    CHECK(px[10 * 32 + 10] == red && px[19 * 32 + 19] == red && px[20 * 32 + 20] == 0);

    // Even-odd rule: an inner ring makes a hole.
    c.clear(0);
    f.moveTo(0, 0); f.lineTo(30, 0); f.lineTo(30, 30); f.lineTo(0, 30); f.close();
    f.moveTo(10, 10); f.lineTo(20, 10); f.lineTo(20, 20); f.lineTo(10, 20); f.close();
    f.fill(c, red);
    CHECK(px[5 * 32 + 5] == red && px[15 * 32 + 15] == 0);

    // Lines far outside the canvas are clipped, not walked pixel by pixel.
    c.clear(0);
    c.line(-1e6f, 16, 1e6f, 16, red);
    CHECK(px[16 * 32 + 0] == red && px[16 * 32 + 31] == red);

    // Text: width matches what gets drawn; unknown characters do not crash.
    CHECK(Canvas::textWidth("AB") == Canvas::textWidth("A") + Canvas::textWidth("B"));
    CHECK(Canvas::textWidth("ab") == Canvas::textWidth("AB"));          // unicase font
    CHECK(Canvas::textWidth("VELOCITÀ") == Canvas::textWidth("VELOCITA"));
    c.text(2, 12, "Zürich €", red);
    c.setClip(0, 0, 4, 4);
    c.fillRect(0, 0, 32, 32, 0x1234);
    CHECK(px[3 * 32 + 3] == 0x1234 && px[4 * 32 + 4] != 0x1234);
}

// ----------------------------------------------------------------- json ------

static const char kSample[] = R"({"ac":[
 {"hex":"4ca82e","type":"adsb_icao","flight":"ITY064  ","r":"EI-DTN","t":"A320","alt_baro":28775,
  "gs":432.3,"track":267.75,"baro_rate":384,"category":"A3","lat":41.386755,"lon":10.549558,
  "nav_modes":["autopilot","vnav"],"squawk":"7700","seen_pos":0.5,"mlat":[],"tisb":[],"messages":12345},
 {"hex":"~2f00aa","flight":"GROUND1","alt_baro":"ground","gs":12.0,"true_heading":90.0,"lat":41.8,"lon":12.25},
 {"hex":"abcdef","flight":"NOPOS"},
 {"hex":"300000","r":"I-ÀBCD","lat":42.0,"lon":12.0,"alt_geom":3500,"geom_rate":-640}
],"msg":"No error","now":1796505975000,"total":4,"ctime":1,"ptime":0})";

struct Collected {
    std::vector<Aircraft> list;
    std::vector<float> ages;
};

static void collect(void* ctx, const Aircraft& a, float age) {
    auto* c = static_cast<Collected*>(ctx);
    c->list.push_back(a);
    c->ages.push_back(age);
}

static void testJson() {
    Collected got;
    CHECK(parseAircraftJson(kSample, std::strlen(kSample), collect, &got) == 3);
    CHECK(got.list.size() == 3);
    if (got.list.size() == 3) {
        const Aircraft& a = got.list[0];
        CHECK(a.hex == 0x4CA82E);
        CHECK(!std::strcmp(a.callsign, "ITY064"));
        CHECK(a.emergency == 3);  // "squawk":"7700"
        CHECK(!std::strcmp(a.type, "A320"));
        CHECK(!std::strcmp(a.reg, "EI-DTN"));
        CHECK(a.altFt == 28775 && !a.onGround);
        CHECK_NEAR(a.gsKt, 432.3, 0.01);
        CHECK_NEAR(a.trackDeg, 267.75, 0.01);
        CHECK(a.vrateFpm == 384 && a.category == 0xA3 && a.hasTrack);
        CHECK_NEAR(a.pos.lat, 41.386755, 1e-9);
        CHECK_NEAR(got.ages[0], 0.5, 1e-6);

        const Aircraft& g = got.list[1];
        CHECK(g.onGround && g.altFt == 0 && g.hasTrack);
        CHECK(g.hex == 0x012F00AA);  // non-ICAO addresses stay distinct
        CHECK_NEAR(g.trackDeg, 90, 1e-6);

        const Aircraft& h = got.list[2];
        CHECK(h.altFt == 3500 && h.vrateFpm == -640 && !h.hasTrack);
        CHECK(!std::strcmp(h.reg, "I-\xC3\x80" "BCD"));  // À decoded to UTF-8
    }

    // Empty area and malformed input.
    const char empty[] = R"({"ac":[],"total":0})";
    CHECK(parseAircraftJson(empty, std::strlen(empty), collect, &got) == 0);
    const char nullList[] = R"({"ac":null})";
    CHECK(parseAircraftJson(nullList, std::strlen(nullList), collect, &got) == 0);
    const char cut[] = R"({"ac":[{"hex":"4ca82e","lat":41.0,"lo)";
    CHECK(parseAircraftJson(cut, std::strlen(cut), collect, &got) == -1);
    const char html[] = "<html>503</html>";
    CHECK(parseAircraftJson(html, std::strlen(html), collect, &got) == -1);
    const char other[] = R"({"error":"rate limited"})";
    CHECK(parseAircraftJson(other, std::strlen(other), collect, &got) == -1);

    // Strings longer than the destination are cut on a character boundary.
    const char longName[] = R"({"ac":[{"hex":"1","lat":1,"lon":1,"r":"ABCDEFGHéXYZ"}]})";
    got.list.clear();
    CHECK(parseAircraftJson(longName, std::strlen(longName), collect, &got) == 1);
    CHECK(got.list.size() == 1 && !std::strcmp(got.list[0].reg, "ABCDEFGH"));

    // Numbers out of any sensible range are tamed, positions off the Earth dropped.
    const char wild[] = R"({"ac":[
      {"hex":"1","lat":1e30,"lon":2},
      {"hex":"2","lat":45,"lon":181},
      {"hex":"3","lat":45,"lon":9,"gs":1e30,"track":-1e9,"alt_baro":1e12,"baro_rate":-1e9,"seen_pos":1e9}]})";
    got.list.clear();
    CHECK(parseAircraftJson(wild, std::strlen(wild), collect, &got) == 1);
    CHECK(got.list.size() == 1 && got.list[0].hex == 3);
    CHECK(got.list[0].gsKt <= 5000 && got.list[0].trackDeg >= 0 && got.list[0].trackDeg <= 360);
    CHECK(got.list[0].altFt == 200000 && got.list[0].vrateFpm == -32000);

    const char route[] = R"({"response":{"flightroute":{"callsign":"RYR4LK","airline":{"name":"Ryanair","icao":"RYR"},
      "origin":{"iata_code":"VIE","municipality":"Vienna","name":"Vienna International Airport"},
      "destination":{"iata_code":"FCO","municipality":"Rome","latitude":41.8}}}})";
    Route r;
    std::strcpy(r.callsign, "RYR4LK");
    CHECK(parseRouteJson(route, std::strlen(route), r));
    CHECK(r.state == Route::State::Known);
    CHECK(!std::strcmp(r.from, "VIE") && !std::strcmp(r.to, "FCO"));
    CHECK(!std::strcmp(r.fromName, "Vienna") && !std::strcmp(r.toName, "Rome"));
    CHECK(!std::strcmp(r.airline, "Ryanair"));
    CHECK(!r.hasAirports);  // this answer gives only one coordinate per airport
    CHECK(r.fits({0, 0}));  // without coordinates nothing can be ruled out

    // The route database is keyed by callsign and can be out of date: an
    // aircraft over Rome is not flying from Dublin to Killarney.
    const char stale[] = R"({"response":{"flightroute":{"callsign":"RYR2NN",
      "origin":{"iata_code":"DUB","municipality":"Dublin","latitude":53.4213,"longitude":-6.27007},
      "destination":{"iata_code":"KIR","municipality":"Killarney","latitude":52.1809,"longitude":-9.52378}}}})";
    Route old;
    CHECK(parseRouteJson(stale, std::strlen(stale), old));
    CHECK(old.state == Route::State::Known && old.hasAirports);
    CHECK_NEAR(old.fromPos.lat, 53.4213, 1e-6);
    CHECK_NEAR(old.toPos.lon, -9.52378, 1e-6);
    CHECK(!old.fits({41.65, 11.43}));  // over the sea west of Rome
    CHECK(old.fits({52.8, -8.0}));     // between the two

    const LatLon fco{41.8003, 12.2389}, cdg{49.0097, 2.5479}, jfk{40.6413, -73.7781};
    CHECK(routePlausible(fco, cdg, {41.9, 12.3}));    // just departed
    CHECK(routePlausible(fco, cdg, {45.5, 7.5}));     // over the Alps
    CHECK(routePlausible(fco, cdg, {48.0, 6.5}));     // arriving from the east
    CHECK(!routePlausible(fco, cdg, {52.5, 13.4}));   // Berlin is not on the way
    CHECK(routePlausible(fco, jfk, {55.0, -30.0}));   // the northern Atlantic track
    CHECK(!routePlausible(fco, jfk, {25.0, 55.0}));   // Dubai
    CHECK(routePlausible(fco, fco, {42.5, 12.0}));    // a local flight back to the same airport

    const char unknown[] = R"({"response":"unknown callsign"})";
    Route u;
    CHECK(parseRouteJson(unknown, std::strlen(unknown), u));
    CHECK(u.state == Route::State::NotFound);
}

// -------------------------------------------------------------- traffic ------

static Aircraft plane(uint32_t hex, double lat, double lon, float gs, float track) {
    Aircraft a;
    a.hex = hex;
    a.pos = {lat, lon};
    a.gsKt = gs;
    a.trackDeg = track;
    a.hasTrack = true;
    a.altFt = 30000;
    return a;
}

static void testTraffic() {
    Traffic t;
    t.beginSnapshot();
    t.add(plane(1, 42, 12, 360, 0), 0);
    t.add(plane(2, 43, 13, 0, 0), 0);
    t.endSnapshot();
    CHECK(t.count() == 2);

    // 360 kt north for 10 s = 1 NM = 1/60 degree.
    t.advance(10);
    const Aircraft* a = t.find(1);
    CHECK(a != nullptr);
    if (a) CHECK_NEAR(a->pos.lat, 42 + 1.0 / 60, 2e-4);
    CHECK_NEAR(t.find(2)->pos.lat, 43, 1e-9);

    // A new snapshot drops what is missing and resets the coasting time.
    t.beginSnapshot();
    t.add(plane(1, 42.5, 12, 360, 0), 0);
    t.add(plane(3, 44, 14, 100, 180), 0);
    t.endSnapshot();
    CHECK(t.count() == 2 && t.find(2) == nullptr && t.find(3) != nullptr);
    CHECK_NEAR(t.find(1)->pos.lat, 42.5, 1e-9);

    // Dead reckoning stops after kMaxCoastSec.
    t.advance(Traffic::kMaxCoastSec + 1);
    const double lat = t.find(1)->pos.lat;
    t.advance(60);
    CHECK_NEAR(t.find(1)->pos.lat, lat, 1e-12);

    // A report that is already old is brought forward.
    t.beginSnapshot();
    t.add(plane(9, 10, 10, 360, 0), 10);
    t.endSnapshot();
    CHECK_NEAR(t.find(9)->pos.lat, 10 + 1.0 / 60, 2e-4);

    RouteCache rc;
    CHECK(rc.find("AAA1") == nullptr);
    CHECK(rc.markPending("AAA1", 1000));
    CHECK(!rc.markPending("AAA1", 1000));
    CHECK(rc.find("AAA1")->state == Route::State::Pending);
    // A request that got no answer is dropped after the timeout, and only then.
    rc.expirePending(1000 + 14000, 15000);
    CHECK(rc.find("AAA1") != nullptr);
    rc.expirePending(1000 + 16000, 15000);
    CHECK(rc.find("AAA1") == nullptr);
    CHECK(rc.markPending("AAA1", 0xFFFFFF00u));  // the millisecond clock wraps after 49 days
    rc.expirePending(0x00000100u, 15000);         // 512 ms later
    CHECK(rc.find("AAA1") != nullptr);
    Route r;
    std::strcpy(r.callsign, "AAA1");
    std::strcpy(r.from, "FCO");
    r.state = Route::State::Known;
    rc.put(r);
    CHECK(rc.find("AAA1")->state == Route::State::Known);
    // Filling the cache evicts the least recently used entry, not a fresh one.
    for (int i = 0; i < RouteCache::kSize + 4; ++i) {
        char cs[9];
        std::snprintf(cs, sizeof cs, "B%d", i);
        rc.markPending(cs, 0);
        rc.find("AAA1");
    }
    CHECK(rc.find("AAA1") != nullptr);
    CHECK(rc.find("B0") == nullptr);
    // A lookup that could not be made is forgotten, so that it can be asked again.
    rc.forget("AAA1");
    CHECK(rc.find("AAA1") == nullptr);
    CHECK(rc.markPending("AAA1", 0));
    // Answers are never expired.
    rc.put(r);
    rc.expirePending(1u << 30, 15000);
    CHECK(rc.find("AAA1")->state == Route::State::Known);
}

// ------------------------------------------------------------- settings ------

struct WifiLog : WifiSink {
    int clears = 0;
    std::vector<std::string> entries;
    void wifiClear() override { ++clears; }
    void wifiAdd(const char* ssid, const char* pass) override {
        entries.push_back(std::string(ssid) + "/" + pass);
    }
    void wifiRemove(const char* ssid) override { entries.push_back(std::string("-") + ssid); }
};

static void testSettings() {
    Settings s;
    s.setDefaults();
    // As a new device starts: the app finds it at any time, and it never
    // rests or switches off by itself until someone chooses so.
    CHECK(s.phoneAlways && s.dimAfterSec == 30 && s.screenTimeoutSec == 0 && s.offAfterSec == 0);
    CHECK(s.trails == Trails::Selected);
    s.placeCount = 2;
    std::strcpy(s.places[1].name, "LAVORO");
    s.places[1].pos = {45.4642, 9.19};
    s.activePlace = 1;
    s.zoom = 4;
    s.brightness = 30;
    s.filter = Filter::High;
    s.units = Units::Metric;
    s.screenTimeoutSec = 1200;
    s.dimAfterSec = 300;
    s.offAfterSec = 1800;
    s.trails = Trails::Radar;
    s.relief = ReliefStyle::Tinted;
    s.refreshSec = 12;
    s.language = Language::Italian;
    std::strcpy(s.timezone, "GMT0BST,M3.5.0/1,M10.5.0");

    uint8_t buf[256];
    const size_t n = encodeSettings(s, buf, sizeof buf);
    CHECK(n > 0);
    Settings t;
    t.setDefaults();
    CHECK(applySettings(t, buf, n));
    CHECK(t.placeCount == 2 && t.activePlace == 1 && t.zoom == 4 && t.brightness == 30);
    CHECK(t.filter == Filter::High && t.units == Units::Metric);
    CHECK(t.screenTimeoutSec == 1200 && t.refreshSec == 12 && t.dimAfterSec == 300 && t.offAfterSec == 1800);
    CHECK(t.trails == Trails::Radar);
    CHECK(t.relief == ReliefStyle::Tinted);
    {
        Settings odd = t;
        const uint8_t unknown[] = {tlv::kTrails, 1, 9};  // a style from a newer app: the usual one
        CHECK(applySettings(odd, unknown, sizeof unknown) && odd.trails == Trails::Selected);
        const uint8_t relief[] = {tlv::kRelief, 1, 3};
        CHECK(applySettings(odd, relief, sizeof relief) && odd.relief == ReliefStyle::Shaded);
        Settings fresh;
        fresh.setDefaults();
        CHECK(fresh.relief == ReliefStyle::Shaded);  // as the device starts: it shows once the card has the relief
    }
    t.offAfterSec = 0;
    {
        // No two places with one name: the later takes the first free number,
        // and a name too long for it is cut by whole letters. The display has
        // one case, so capitals and small letters are the same name.
        Place taken[4];
        std::strcpy(taken[0].name, "ROME");
        std::strcpy(taken[1].name, "Palermo");
        std::strcpy(taken[2].name, "ROME 2");
        std::strcpy(taken[3].name, "WWWWWWWWWWWWWWWWWWWWÀ");  // 22 bytes, the last letter two of them
        char name[Place::kNameMax + 1] = "MILAN";
        uniquePlaceName(name, taken, 4);
        CHECK(!std::strcmp(name, "MILAN"));
        std::strcpy(name, "ROME");
        uniquePlaceName(name, taken, 4);
        CHECK(!std::strcmp(name, "ROME 3"));
        uniquePlaceName(name, taken, 1);  // unlike the first only: it may stay
        CHECK(!std::strcmp(name, "ROME 3"));
        std::strcpy(name, "PALERMO");
        uniquePlaceName(name, taken, 4);
        CHECK(!std::strcmp(name, "PALERMO 2"));
        std::strcpy(name, taken[3].name);
        uniquePlaceName(name, taken, 4);
        CHECK(!std::strcmp(name, "WWWWWWWWWWWWWWWWWWWW 2"));
        std::strcpy(name, "");
        Place unnamed[1];
        uniquePlaceName(name, unnamed, 1);
        CHECK(!name[0]);

        // Whoever sends the list (the app, an older one, saved settings).
        Settings twice;
        twice.setDefaults();
        twice.placeCount = 3;
        for (Place& p : twice.places) std::strcpy(p.name, "HOME");
        twice.sanitize();
        CHECK(!std::strcmp(twice.places[0].name, "HOME") && !std::strcmp(twice.places[1].name, "HOME 2"));
        CHECK(!std::strcmp(twice.places[2].name, "HOME 3"));
    }
    {
        // The light is lowered before the display rests: whoever sets the two
        // times (the phone, saved settings), one that is not the shorter gives
        // way to the longest that is, or to none.
        const uint8_t sleepSoon[] = {tlv::kScreenTimeout, 2, 120, 0};
        CHECK(applySettings(t, sleepSoon, sizeof sleepSoon) && t.screenTimeoutSec == 120 && t.dimAfterSec == 60);
        const uint8_t dimLate[] = {tlv::kDimAfter, 2, 0x2C, 0x01};  // five minutes
        CHECK(applySettings(t, dimLate, sizeof dimLate) && t.screenTimeoutSec == 120 && t.dimAfterSec == 60);
        const uint8_t sleepAtOnce[] = {tlv::kScreenTimeout, 2, 20, 0};
        CHECK(applySettings(t, sleepAtOnce, sizeof sleepAtOnce) && t.dimAfterSec == 0);
        const uint8_t neverSleep[] = {tlv::kScreenTimeout, 2, 0, 0, tlv::kDimAfter, 2, 0x2C, 0x01};
        CHECK(applySettings(t, neverSleep, sizeof neverSleep) && t.screenTimeoutSec == 0 && t.dimAfterSec == 300);
        const uint8_t oneByte[] = {tlv::kDimAfter, 1, 30};  // as it was saved when it was a byte
        CHECK(applySettings(t, oneByte, sizeof oneByte) && t.dimAfterSec == 30);
        // The device switching itself off comes last: the display's rest gives way to it, and the light to both.
        const uint8_t late[] = {tlv::kScreenTimeout, 2, 0xB0, 0x04, tlv::kDimAfter, 2, 0x2C, 0x01};  // 20 and 5 minutes
        CHECK(applySettings(t, late, sizeof late) && t.screenTimeoutSec == 1200 && t.dimAfterSec == 300);
        const uint8_t offSoon[] = {tlv::kOffAfter, 2, 0x2C, 0x01};  // five minutes
        CHECK(applySettings(t, offSoon, sizeof offSoon));
        CHECK(t.offAfterSec == 300 && t.screenTimeoutSec == 120 && t.dimAfterSec == 60);
        const uint8_t noRest[] = {tlv::kScreenTimeout, 2, 0, 0, tlv::kDimAfter, 2, 0x2C, 0x01};
        CHECK(applySettings(t, noRest, sizeof noRest) && t.screenTimeoutSec == 0 && t.dimAfterSec == 120);
        const uint8_t offNever[] = {tlv::kOffAfter, 2, 0, 0, tlv::kDimAfter, 2, 0x2C, 0x01};
        CHECK(applySettings(t, offNever, sizeof offNever) && t.offAfterSec == 0 && t.dimAfterSec == 300);
    }
    CHECK(t.language == Language::Italian);
    CHECK(!std::strcmp(t.timezone, "GMT0BST,M3.5.0/1,M10.5.0"));
    CHECK(!std::strcmp(t.places[1].name, "LAVORO"));
    CHECK_NEAR(t.places[1].pos.lat, 45.4642, 1e-5);
    CHECK(encodeSettings(s, buf, 10) == 0);  // too small: refuse, never overflow
    CHECK(encodeSettings(s, buf, 40) == 0);

    // A place's name is as long as a name on the map, 22 bytes; a longer one
    // that comes in is cut, never in the middle of a letter.
    CHECK(utf8Fit("CITTÀ", 6, 5) == 4 && utf8Fit("CITTÀ", 6, 6) == 6 && utf8Fit("ABC", 3, 2) == 2);
    {
        Settings big;
        big.setDefaults();
        big.placeCount = Settings::kMaxPlaces;
        for (int i = 0; i < Settings::kMaxPlaces; ++i) {  // 22 bytes each, and no two alike
            std::snprintf(big.places[i].name, sizeof big.places[i].name, "REGGIO NELL'EMILIA 12%d", i);
        }
        std::memset(big.timezone, 'X', sizeof big.timezone - 1);
        big.timezone[sizeof big.timezone - 1] = 0;
        uint8_t room[kSettingsMaxBytes];
        const size_t used = encodeSettings(big, room, sizeof room);
        CHECK(used > 0);
        Settings back;
        back.setDefaults();
        CHECK(applySettings(back, room, used) && back.placeCount == Settings::kMaxPlaces);
        CHECK(!std::strcmp(back.places[5].name, "REGGIO NELL'EMILIA 125"));

        // 21 letters, then À (two bytes) across the limit.
        const char tooLong[] = "AAAAAAAAAAAAAAAAAAAAAÀ";
        uint8_t places[2 + 2 + 8 + sizeof tooLong - 1] = {tlv::kPlacesClear, 0, tlv::kPlace, uint8_t(sizeof places - 4)};
        std::memcpy(places + 12, tooLong, sizeof tooLong - 1);
        CHECK(applySettings(back, places, sizeof places));
        CHECK(back.placeCount == 1 && !std::strcmp(back.places[0].name, "AAAAAAAAAAAAAAAAAAAAA"));
    }

    // Hostile values are made legal; unknown tags are ignored.
    const uint8_t odd[] = {tlv::kZoom, 1, 200, tlv::kBrightness, 1, 255, 99, 2, 1, 2,
                           tlv::kFilter, 1, 77, tlv::kActivePlace, 1, 9, tlv::kRefresh, 1, 0};
    CHECK(applySettings(t, odd, sizeof odd));
    CHECK(t.zoom == kZoomCount - 1 && t.brightness == 100 && t.filter == Filter::All);
    CHECK(t.activePlace == 0 && t.refreshSec == 3);
    const uint8_t truncated[] = {tlv::kZoom, 5, 1};
    CHECK(!applySettings(t, truncated, sizeof truncated));
    const uint8_t noPlaces[] = {tlv::kPlacesClear, 0};
    CHECK(applySettings(t, noPlaces, sizeof noPlaces));
    CHECK(t.placeCount == 1);  // there is always somewhere to look at

    WifiLog log;
    const uint8_t wifi[] = {tlv::kWifiClear, 0, tlv::kWifiAdd, 9, 4, 'c', 'a', 's', 'a', 'p', 'w', 'd', '1'};
    CHECK(applySettings(t, wifi, sizeof wifi, &log));
    CHECK(log.clears == 1 && log.entries.size() == 1 && log.entries[0] == "casa/pwd1");
    const uint8_t forget[] = {tlv::kWifiRemove, 4, 'c', 'a', 's', 'a'};
    CHECK(applySettings(t, forget, sizeof forget, &log));
    CHECK(log.entries.size() == 2 && log.entries[1] == "-casa");
}

// ------------------------------------------------------------- protocol ------

static void testProtocol() {
    Aircraft a = plane(0x4CA82E, 41.386755, -10.549558, 432.3f, 267.75f);
    std::strcpy(a.callsign, "ITY064");
    std::strcpy(a.type, "A320");
    std::strcpy(a.reg, "EI-DTN");
    a.altFt = 28775;
    a.vrateFpm = -1216;
    a.category = 0xA3;
    a.emergency = 2;
    uint8_t rec[proto::kTrafficRecordSize];
    proto::encodeTrafficRecord(a, 1.2f, rec);
    Aircraft b;
    float age = 0;
    proto::decodeTrafficRecord(rec, b, age);
    CHECK(b.hex == a.hex && b.hasTrack && !b.onGround);
    CHECK_NEAR(b.pos.lat, a.pos.lat, 1e-5);
    CHECK_NEAR(b.pos.lon, a.pos.lon, 1e-5);
    CHECK(b.altFt == 28775 && b.vrateFpm == -1216 && b.category == 0xA3);
    CHECK_NEAR(b.gsKt, 432.3, 0.05);
    CHECK_NEAR(b.trackDeg, 267.75, 0.005);
    CHECK_NEAR(age, 1.2, 0.05);
    CHECK(!std::strcmp(b.callsign, "ITY064") && !std::strcmp(b.type, "A320") && !std::strcmp(b.reg, "EI-DTN"));
    CHECK(b.emergency == a.emergency);

    a.onGround = true;
    a.hasTrack = false;
    proto::encodeTrafficRecord(a, 0, rec);
    proto::decodeTrafficRecord(rec, b, age);
    CHECK(b.onGround && !b.hasTrack && b.hex == a.hex);

    // A message split into small packets comes back identical.
    std::vector<uint8_t> msg(1000);
    for (size_t i = 0; i < msg.size(); ++i) msg[i] = uint8_t(i * 7);
    proto::Fragmenter frag(msg.data(), msg.size(), 20);
    proto::Reassembler re;
    uint8_t pkt[20];
    int packets = 0;
    bool done = false;
    while (size_t n = frag.next(pkt)) {
        CHECK(n <= 20);
        CHECK(!done);
        done = re.push(pkt, n);
        ++packets;
    }
    CHECK(done && re.message() == msg && packets == 53);

    // A message that fits in one packet; a restart in the middle of another.
    const uint8_t tiny[] = {0x05};
    proto::Fragmenter one(tiny, 1, 20);
    CHECK(one.next(pkt) == 2 && pkt[0] == (proto::kFirst | proto::kLast));
    CHECK(re.push(pkt, 2) && re.message().size() == 1);
    CHECK(one.next(pkt) == 0);
    const uint8_t orphan[] = {0, 1, 2, 3};
    re.reset();
    CHECK(!re.push(orphan, sizeof orphan));           // no start seen: ignored
    const uint8_t start[] = {proto::kFirst, 9, 9};
    CHECK(!re.push(start, sizeof start));
    const uint8_t restart[] = {proto::kFirst | proto::kLast, 4};
    CHECK(re.push(restart, sizeof restart) && re.message().size() == 1 && re.message()[0] == 4);

    uint8_t buf[proto::kRouteMsgSize + 16];  // the largest message encoded below is a Route
    proto::Hello h{proto::kVersion, 1796505975u, 60}, h2;
    CHECK(proto::decodeHello(buf, proto::encodeHello(h, buf), h2));
    CHECK(h2.version == proto::kVersion && h2.unixTime == h.unixTime && h2.tzOffsetMin == 60);

    proto::ViewMsg v, v2;
    v.center = {-33.8688, 151.2093};
    v.radiusNm = 250;
    v.refreshSec = 8;
    v.flags = proto::kViewWantTraffic;
    CHECK(proto::decodeView(buf, proto::encodeView(v, buf), v2));
    CHECK_NEAR(v2.center.lat, v.center.lat, 1e-5);
    CHECK_NEAR(v2.center.lon, v.center.lon, 1e-5);
    CHECK(v2.radiusNm == 250 && v2.refreshSec == 8 && v2.flags == proto::kViewWantTraffic);

    Route r, r2;
    std::strcpy(r.callsign, "RYR4LK");
    std::strcpy(r.from, "VIE");
    std::strcpy(r.to, "FCO");
    std::strcpy(r.fromName, "Vienna");
    std::strcpy(r.toName, "Rome");
    std::strcpy(r.airline, "Ryanair");
    r.state = Route::State::Known;
    CHECK(proto::encodeRoute(r, buf) == proto::kRouteMsgSize);
    CHECK(proto::decodeRoute(buf, proto::kRouteMsgSize, r2));
    CHECK(r2.state == Route::State::Known && !std::strcmp(r2.from, "VIE") && !std::strcmp(r2.toName, "Rome"));
    CHECK(!r2.hasAirports);
    CHECK(!proto::decodeRoute(buf, 10, r2));  // short message refused
    // With the airports' coordinates the device can tell a stale route.
    r.hasAirports = true;
    r.fromPos = {48.1103, 16.5697};
    r.toPos = {41.8003, 12.2389};
    proto::encodeRoute(r, buf);
    CHECK(proto::decodeRoute(buf, proto::kRouteMsgSize, r2) && r2.hasAirports);
    CHECK_NEAR(r2.fromPos.lon, 16.5697, 1e-5);
    CHECK_NEAR(r2.toPos.lat, 41.8003, 1e-5);
    CHECK(r2.fits({45.0, 14.0}) && !r2.fits({60.0, 25.0}));
    // A sender that stops before the coordinates is still understood.
    CHECK(proto::decodeRoute(buf, proto::kRouteMsgBase, r2) && !r2.hasAirports && r2.state == Route::State::Known);

    char cs[9];
    CHECK(proto::decodeRouteReq(buf, proto::encodeRouteReq("EJU84QC", buf), cs) && !std::strcmp(cs, "EJU84QC"));
    LatLon p;
    CHECK(proto::decodeLocation(buf, proto::encodeLocation({41.9, 12.5}, buf), p));
    CHECK_NEAR(p.lat, 41.9, 1e-5);
}

// ---------------------------------------------------------- file messages ----

static void testFileMessages() {
    // The checksum is zlib's: the standard check value, and the same result in pieces.
    const uint8_t digits[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    CHECK(proto::crc32(0, digits, sizeof digits) == 0xCBF43926u);
    CHECK(proto::crc32(proto::crc32(0, digits, 4), digits + 4, 5) == 0xCBF43926u);
    CHECK(proto::crc32(0, digits, 0) == 0);

    CHECK(proto::plainFileName("basemap.prmap") && proto::plainFileName("firmware.bin"));
    CHECK(proto::plainFileName("a-b_c.1234567890") && !proto::plainFileName("a-b_c.12345678901"));  // 16 at most
    CHECK(!proto::plainFileName("") && !proto::plainFileName(".hidden") && !proto::plainFileName("../log.txt"));
    CHECK(!proto::plainFileName("a/b") && !proto::plainFileName("a b") && !proto::plainFileName("caff\xc3\xa8"));

    uint8_t buf[proto::kCardInfoMax];
    proto::FileBeginMsg fb, fb2;
    std::strcpy(fb.name, "basemap.prmap");
    fb.size = 21659900;
    fb.crc = 0xDEADBEEF;
    CHECK(proto::encodeFileBegin(fb, buf) == proto::kFileBeginSize);
    CHECK(proto::decodeFileBegin(buf, proto::kFileBeginSize, fb2));
    CHECK(!std::strcmp(fb2.name, "basemap.prmap") && fb2.size == 21659900 && fb2.crc == 0xDEADBEEF);
    CHECK(!proto::decodeFileBegin(buf, proto::kFileBeginSize - 1, fb2));

    CHECK(proto::encodeFileDataHeader(123456, buf) == proto::kFileDataHeader);
    buf[5] = 7;
    buf[6] = 8;
    uint32_t offset = 0;
    const uint8_t* data = nullptr;
    size_t dataLen = 0;
    CHECK(proto::decodeFileData(buf, 7, offset, data, dataLen) && offset == 123456 && dataLen == 2 && data[1] == 8);
    CHECK(proto::decodeFileData(buf, 5, offset, data, dataLen) && dataLen == 0);
    CHECK(!proto::decodeFileData(buf, 4, offset, data, dataLen));

    proto::CardAskMsg ask, ask2;
    ask.action = proto::CardAction::Delete;
    std::strcpy(ask.name, "log.old");
    CHECK(proto::encodeCardAsk(ask, buf) == proto::kCardAskSize);
    CHECK(proto::decodeCardAsk(buf, proto::kCardAskSize, ask2));
    CHECK(ask2.action == proto::CardAction::Delete && !std::strcmp(ask2.name, "log.old"));
    CHECK(proto::decodeCardAsk(buf, 2, ask2) && ask2.name[0] == 0);  // an action without a name is enough

    proto::FileStateMsg fs, fs2;
    std::strcpy(fs.name, "firmware.bin");
    fs.size = 1500000;
    fs.next = 70000;
    fs.written = 65536;
    fs.window = 65536;
    fs.status = proto::FileStatus::Resend;
    CHECK(proto::encodeFileState(fs, buf) == proto::kFileStateSize);
    CHECK(proto::decodeFileState(buf, proto::kFileStateSize, fs2));
    CHECK(!std::strcmp(fs2.name, "firmware.bin") && fs2.size == 1500000 && fs2.next == 70000);
    CHECK(fs2.written == 65536 && fs2.window == 65536 && fs2.status == proto::FileStatus::Resend);

    proto::CardInfoMsg ci, ci2;
    ci.state = proto::CardState::Ready;
    ci.sizeMb = 3780;
    ci.freeMb = 3749;
    std::strcpy(ci.firmware, "0.9.1");
    ci.fileCount = 3;
    std::strcpy(ci.files[0].name, "basemap.prmap");
    ci.files[0].size = 21659900;
    std::strcpy(ci.files[1].name, "log.txt");
    ci.files[1].size = 109000;
    std::strcpy(ci.files[2].name, "a-b_c.1234567890");  // a name that fills its field
    ci.files[2].size = 1;
    // ... and the files this firmware downloads: the map it has, a list it has not.
    ci.dataCount = 2;
    std::strcpy(ci.data[0].name, "basemap.prmap");
    ci.data[0].format = 2;
    ci.data[0].size = 21659900;
    ci.data[0].crc = 0xaa76d01e;
    ci.data[0].crcKnown = true;
    std::strcpy(ci.data[1].name, "aircraft.pracf");
    ci.data[1].format = 300;
    const size_t n = proto::encodeCardInfo(ci, buf);
    const size_t filesEnd = proto::kCardInfoBase + 3 * proto::kCardFileSize;
    CHECK(n == filesEnd + 1 + 2 * proto::kCardDataSize);
    CHECK(proto::decodeCardInfo(buf, n, ci2));
    CHECK(ci2.dataCount == 2 && !std::strcmp(ci2.data[0].name, "basemap.prmap") && ci2.data[0].format == 2);
    CHECK(ci2.data[0].size == 21659900 && ci2.data[0].crc == 0xaa76d01e && ci2.data[0].crcKnown);
    CHECK(!std::strcmp(ci2.data[1].name, "aircraft.pracf") && ci2.data[1].format == 300 && ci2.data[1].size == 0 &&
          !ci2.data[1].crcKnown);
    // An older firmware ends its message with the files; one cut short has what it holds whole.
    CHECK(proto::decodeCardInfo(buf, filesEnd, ci2) && ci2.fileCount == 3 && ci2.dataCount == 0);
    CHECK(proto::decodeCardInfo(buf, filesEnd + 1, ci2) && ci2.dataCount == 0);
    CHECK(proto::decodeCardInfo(buf, n - 1, ci2) && ci2.fileCount == 3 && ci2.dataCount == 1);
    CHECK(ci2.state == proto::CardState::Ready && ci2.sizeMb == 3780 && ci2.freeMb == 3749);
    CHECK(!std::strcmp(ci2.firmware, "0.9.1") && ci2.fileCount == 3);
    CHECK(!std::strcmp(ci2.files[0].name, "basemap.prmap") && ci2.files[0].size == 21659900);
    CHECK(!std::strcmp(ci2.files[2].name, "a-b_c.1234567890") && ci2.files[2].size == 1);
    // A message cut short lists only the files it holds whole.
    CHECK(proto::decodeCardInfo(buf, filesEnd - 1, ci2) && ci2.fileCount == 2 && ci2.dataCount == 0);
    CHECK(!proto::decodeCardInfo(buf, proto::kCardInfoBase - 1, ci2));
    ci.fileCount = 40;  // more than fit: the first kCardFilesMax, and the same for the others
    ci.dataCount = 40;
    CHECK(proto::encodeCardInfo(ci, buf) == sizeof buf);
    CHECK(proto::decodeCardInfo(buf, sizeof buf, ci2) && ci2.fileCount == proto::kCardFilesMax &&
          ci2.dataCount == proto::kCardDataMax);
}

// ----------------------------------------------------------- file receiver ----

// The device's folder on the card, in memory.
struct MemStore : FileStore {
    std::map<std::string, std::vector<uint8_t>> files;
    std::string openName;
    bool present = true;
    uint64_t free = UINT64_MAX;
    int appendsBeforeFailure = -1;  // -1: they never fail
    int creates = 0;
    std::function<void()> onCreate, onReplace;  // to step in while the receiver works

    bool ready() override { return present; }
    uint64_t freeBytes() override { return free; }
    int64_t sizeOf(const char* name) override {
        const auto it = files.find(name);
        return it == files.end() ? -1 : int64_t(it->second.size());
    }
    bool create(const char* name) override {
        ++creates;
        if (onCreate) onCreate();
        if (!present) return false;
        files[name].clear();
        openName = name;
        return true;
    }
    bool append(const uint8_t* data, uint32_t len) override {
        if (appendsBeforeFailure == 0 || openName.empty()) return false;
        if (appendsBeforeFailure > 0) --appendsBeforeFailure;
        auto& f = files[openName];
        f.insert(f.end(), data, data + len);
        return true;
    }
    bool close() override {
        openName.clear();
        return true;
    }
    bool replace(const char* from, const char* to) override {
        if (onReplace) onReplace();
        const auto it = files.find(from);
        if (it == files.end()) return false;
        std::vector<uint8_t> bytes = std::move(it->second);
        files.erase(it);
        files[to] = std::move(bytes);
        return true;
    }
    void remove(const char* name) override { files.erase(name); }
};

// The work the writer task does when woken: everything there is.
static int workAll(FileReceiver& rx, FileStore& store, int* tells = nullptr) {
    int steps = 0;
    bool tell = false;
    while (rx.work(store, tell)) {
        ++steps;
        if (tell && tells) ++*tells;
    }
    return steps;
}

static std::vector<uint8_t> someFile(size_t size) {
    std::vector<uint8_t> f(size);
    uint32_t x = 12345;
    for (auto& b : f) b = uint8_t((x = x * 1103515245u + 12345u) >> 16);
    return f;
}

// The phone's side, as the app does it: pieces of `piece` bytes from `next`,
// never past `written + window`; back to `next` when told so. `lose` decides
// which pieces never arrive (by their number since the start).
static proto::FileStatus sendAll(FileReceiver& rx, MemStore& store, const char* name, const std::vector<uint8_t>& file,
                                 uint32_t piece, const std::function<bool(int)>& lose, int* resends = nullptr) {
    const uint32_t size = uint32_t(file.size());
    rx.begin(name, size, proto::crc32(0, file.data(), file.size()));
    workAll(rx, store);
    proto::FileStateMsg st;
    if (!rx.report(st) || st.status != proto::FileStatus::Receiving) return st.status;
    uint32_t sent = st.next, written = st.written, window = st.window;
    int count = 0;
    for (int rounds = 0; rounds < 100000; ++rounds) {
        bool tell = false;
        while (sent < size && sent < written + window) {
            const uint32_t len = std::min(piece, std::min(size - sent, written + window - sent));
            const bool lost = lose(count++);
            if (!lost) {
                const FileReceiver::Next n = rx.data(sent, file.data() + sent, len);
                tell |= n.tellPhone;
                if (n.wakeWriter) {
                    int tells = 0;
                    workAll(rx, store, &tells);
                    tell |= tells > 0;
                }
            }
            sent += len;
        }
        int tells = 0;
        workAll(rx, store, &tells);  // the writer catches up
        if (!(tell || tells)) return proto::FileStatus::Unknown;  // the phone would wait for ever
        if (!rx.report(st)) continue;
        written = st.written;
        if (st.status == proto::FileStatus::Resend) {
            sent = st.next;
            if (resends) ++*resends;
        } else if (st.status != proto::FileStatus::Receiving) {
            return st.status;
        }
    }
    return proto::FileStatus::Unknown;
}

static void testFileReceiver() {
    using proto::FileStatus;
    constexpr uint32_t kCap = 2 * FileReceiver::kBlock;
    static uint8_t buffer[kCap];
    const std::vector<uint8_t> file = someFile(100000);  // six blocks and a bit
    const uint32_t crc = proto::crc32(0, file.data(), file.size());
    proto::FileStateMsg st;

    {   // In order, and in pieces that cross the end of the buffer.
        FileReceiver rx(buffer, kCap);
        MemStore store;
        CHECK(rx.idle() && rx.report(st) && st.status == FileStatus::Unknown);
        CHECK(sendAll(rx, store, "basemap.prmap", file, 238, [](int) { return false; }) == FileStatus::Done);
        CHECK(store.files.count("basemap.prmap") && store.files["basemap.prmap"] == file);
        CHECK(!store.files.count("basemap.prmap.part") && rx.idle());
        CHECK(rx.report(st) && st.written == 100000 && st.next == 100000 && st.window == kCap);
        CHECK(!rx.progress().receiving && rx.progress().written == 100000 && rx.progress().status == FileStatus::Done);
        CHECK(rx.progress().crc == crc);  // for whoever keeps a note of what is on the card
    }
    {   // Lost pieces: the phone is told once per gap, goes back, and the file is whole.
        FileReceiver rx(buffer, kCap);
        MemStore store;
        int resends = 0;
        std::vector<bool> lostOnce(1000, false);
        const auto lose = [&lostOnce](int i) { return (i % 37 == 5 || i % 101 == 0) && i < 1000 && !lostOnce[i] && (lostOnce[i] = true); };
        CHECK(sendAll(rx, store, "map.prmap", file, 200, lose, &resends) == FileStatus::Done);
        CHECK(store.files["map.prmap"] == file && resends >= 5);
    }
    {   // Pieces of the most awkward size: a whole block, and one byte.
        FileReceiver rx(buffer, kCap);
        MemStore store;
        CHECK(sendAll(rx, store, "a.bin", file, FileReceiver::kBlock, [](int) { return false; }) == FileStatus::Done);
        CHECK(sendAll(rx, store, "b.bin", someFile(3000), 1, [](int) { return false; }) == FileStatus::Done);
        CHECK(store.files["a.bin"] == file && store.files["b.bin"] == someFile(3000));
    }
    {   // An empty file, and the same file announced again once whole: nothing travels twice.
        FileReceiver rx(buffer, kCap);
        MemStore store;
        CHECK(sendAll(rx, store, "empty", {}, 238, [](int) { return false; }) == FileStatus::Done);
        CHECK(store.files.count("empty") && store.files["empty"].empty());
        CHECK(sendAll(rx, store, "x.bin", file, 238, [](int) { return false; }) == FileStatus::Done);
        const int creates = store.creates;
        rx.begin("x.bin", 100000, crc);
        workAll(rx, store);
        CHECK(rx.report(st) && st.status == FileStatus::Done && st.written == 100000 && store.creates == creates);
        store.files.erase("x.bin");  // removed meanwhile (by hand, a format): it travels again
        rx.begin("x.bin", 100000, crc);
        workAll(rx, store);
        CHECK(rx.report(st) && st.status == FileStatus::Receiving && st.next == 0 && store.creates == creates + 1);
    }

    // Step by step, as the device lives it.
    FileReceiver rx(buffer, kCap);
    MemStore store;
    FileReceiver::Next n = rx.begin("basemap.prmap", 100000, crc);
    CHECK(n.wakeWriter && !n.tellPhone && !rx.report(st));  // nothing to say until the file is ready
    CHECK(!rx.data(0, file.data(), 238).tellPhone);           // too early: dropped without a word
    bool tell = false;
    CHECK(rx.work(store, tell) && tell && store.files.count("basemap.prmap.part"));
    CHECK(!rx.work(store, tell));
    CHECK(rx.report(st) && st.status == FileStatus::Receiving && st.next == 0 && st.written == 0);
    CHECK(!rx.idle() && rx.progress().receiving && !std::strcmp(rx.progress().name, "basemap.prmap"));
    CHECK(rx.progress().status == FileStatus::Receiving);
    n = rx.data(0, file.data(), 1000);
    CHECK(!n.tellPhone && !n.wakeWriter);
    CHECK(!rx.data(0, file.data(), 1000).tellPhone);            // sent twice: ignored
    n = rx.data(500, file.data() + 500, 1500);                  // half old, half new: the new half is taken
    CHECK(!n.tellPhone && rx.report(st) && st.next == 2000);
    n = rx.data(3000, file.data() + 3000, 100);                 // 2000-2999 never came
    CHECK(n.tellPhone && rx.report(st) && st.status == FileStatus::Resend && st.next == 2000);
    CHECK(!rx.data(3100, file.data() + 3100, 100).tellPhone);   // the phone already knows
    CHECK(rx.report(st) && st.status == FileStatus::Receiving); // told once
    n = rx.data(2000, file.data() + 2000, FileReceiver::kBlock);
    CHECK(!n.tellPhone && n.wakeWriter);                        // a block is full
    // Past the window (nothing written yet, the buffer holds two blocks): back to `next`.
    n = rx.data(2000 + FileReceiver::kBlock, file.data() + 2000 + FileReceiver::kBlock, FileReceiver::kBlock);
    CHECK(n.tellPhone && rx.report(st) && st.status == FileStatus::Resend && st.next == 2000 + FileReceiver::kBlock);
    CHECK(rx.work(store, tell) && tell && rx.report(st) && st.written == FileReceiver::kBlock);
    CHECK(store.files["basemap.prmap.part"].size() == FileReceiver::kBlock);
    // The link drops; the phone comes back and announces the same file: on from `next`.
    n = rx.begin("basemap.prmap", 100000, crc);
    CHECK(n.tellPhone && !n.wakeWriter && rx.report(st) && st.status == FileStatus::Receiving);
    CHECK(st.next == 2000 + FileReceiver::kBlock && st.written == FileReceiver::kBlock);
    // Another file instead: the first one's piece goes, the new one starts.
    n = rx.begin("firmware.bin", 3000, proto::crc32(0, file.data(), 3000));
    CHECK(n.wakeWriter && !rx.report(st));
    CHECK(!rx.data(st.next, file.data(), 10).tellPhone);  // pieces of the old file: dropped
    workAll(rx, store);
    CHECK(!store.files.count("basemap.prmap.part") && store.files.count("firmware.bin.part"));
    CHECK(rx.report(st) && st.status == FileStatus::Receiving && !std::strcmp(st.name, "firmware.bin") && st.next == 0);
    CHECK(rx.data(0, file.data(), 3000).wakeWriter);  // the end of the file
    workAll(rx, store);
    CHECK(rx.report(st) && st.status == FileStatus::Done && store.files["firmware.bin"].size() == 3000);
    CHECK(rx.idle());
    // Pieces after the end: the phone hears once how things stand.
    CHECK(rx.data(3000, file.data(), 10).tellPhone && !rx.data(3000, file.data(), 10).tellPhone);

    // Cancelled half way: the piece on the card goes.
    rx.begin("basemap.prmap", 100000, crc);
    workAll(rx, store);
    rx.data(0, file.data(), FileReceiver::kBlock);
    workAll(rx, store);
    CHECK(store.files["basemap.prmap.part"].size() == FileReceiver::kBlock);
    n = rx.cancel();
    CHECK(n.wakeWriter && !rx.idle());
    workAll(rx, store);
    CHECK(rx.idle() && !store.files.count("basemap.prmap.part"));
    CHECK(rx.report(st) && st.status == FileStatus::Cancelled && !std::strcmp(st.name, "basemap.prmap"));
    CHECK(rx.cancel().tellPhone);  // nothing left to stop: the phone hears how things stand
    CHECK(rx.report(st) && st.status == FileStatus::Cancelled);
    // Announced and cancelled before it started: the report names it.
    rx.begin("other.bin", 10, 0);
    rx.cancel();
    workAll(rx, store);
    CHECK(rx.report(st) && st.status == FileStatus::Cancelled && !std::strcmp(st.name, "other.bin"));
    CHECK(!store.files.count("other.bin.part"));

    // Refusals: a name that could leave the folder, a busy card, no card, a full card.
    const int creates = store.creates;
    rx.begin("../x", 10, 0);
    workAll(rx, store);
    CHECK(rx.report(st) && st.status == FileStatus::BadName && store.creates == creates);
    rx.refuse("firmware.bin", 10, FileStatus::Busy);
    workAll(rx, store);
    CHECK(rx.report(st) && st.status == FileStatus::Busy && !std::strcmp(st.name, "firmware.bin"));
    store.present = false;
    rx.begin("a.bin", 10, 0);
    workAll(rx, store);
    CHECK(rx.report(st) && st.status == FileStatus::NoCard);
    store.present = true;
    store.free = 100000 + FileReceiver::kSpareBytes - 1;
    rx.begin("basemap.prmap", 100000, crc);
    workAll(rx, store);
    CHECK(rx.report(st) && st.status == FileStatus::CardFull && !store.files.count("basemap.prmap.part"));
    store.free = 100000 + FileReceiver::kSpareBytes;
    rx.begin("basemap.prmap", 100000, crc);
    workAll(rx, store);
    CHECK(rx.report(st) && st.status == FileStatus::Receiving);

    // The card stops taking data half way.
    store.appendsBeforeFailure = 1;
    rx.data(0, file.data(), 2 * FileReceiver::kBlock);
    workAll(rx, store);
    CHECK(rx.report(st) && st.status == FileStatus::WriteError && st.written == FileReceiver::kBlock);
    CHECK(!store.files.count("basemap.prmap.part") && rx.idle());
    store.appendsBeforeFailure = -1;

    // Not the file announced: thrown away.
    rx.begin("basemap.prmap", 3000, crc);
    workAll(rx, store);
    rx.data(0, file.data(), 3000);
    workAll(rx, store);
    CHECK(rx.report(st) && st.status == FileStatus::BadChecksum && rx.progress().status == FileStatus::BadChecksum);
    CHECK(!store.files.count("basemap.prmap.part") && !store.files.count("basemap.prmap"));

    // Stepping in while the writer is busy with the card.
    {   // A cancel while the file is being created: it is not received after all.
        FileReceiver r2(buffer, kCap);
        MemStore s2;
        s2.onCreate = [&r2] { r2.cancel(); };
        r2.begin("a.bin", 10, 0);
        workAll(r2, s2);
        CHECK(r2.report(st) && st.status == FileStatus::Cancelled && !s2.files.count("a.bin.part") && r2.idle());
    }
    {   // The same file announced again while it is being created: created once.
        FileReceiver r2(buffer, kCap);
        MemStore s2;
        s2.onCreate = [&r2, crc] { r2.begin("a.bin", 100000, crc); };
        r2.begin("a.bin", 100000, crc);
        workAll(r2, s2);
        CHECK(s2.creates == 1 && r2.report(st) && st.status == FileStatus::Receiving);
    }
    {   // A cancel while a complete file takes its name: it stays, and the phone hears so.
        FileReceiver r2(buffer, kCap);
        MemStore s2;
        s2.onReplace = [&r2] { r2.cancel(); };
        CHECK(sendAll(r2, s2, "a.bin", someFile(5000), 238, [](int) { return false; }) == FileStatus::Done);
        CHECK(s2.files["a.bin"] == someFile(5000) && r2.idle());
    }
}

// -------------------------------------------------------------- basemap ------

// Builds a one-LOD map by hand: a single 180-degree tile holding a square of land.
static std::vector<uint8_t> tinyMap() {
    std::vector<uint8_t> m(32 + 16 + 2 * 8, 0);
    auto p16 = [&](size_t at, uint16_t v) { put16(&m[at], v); };
    auto p32 = [&](size_t at, uint32_t v) { put32(&m[at], v); };
    std::memcpy(&m[0], "PRBM", 4);
    p16(4, 2);
    p16(6, 1);
    p16(32, 18000);  // tile size 180 degrees
    p16(34, 2);      // cols
    p16(36, 1);      // rows
    p32(40, 0);      // any scale
    p32(44, 48);     // index offset
    // tile (1, 0) covers lon 0..180, lat 90..-90: land ring in its middle
    const uint16_t ring[][2] = {{16384, 16384}, {49152, 16384}, {49152, 49152}, {16384, 49152}};
    const uint32_t tileOffset = uint32_t(m.size());
    m.push_back(uint8_t(MapFeature::LandRing));
    m.push_back(0);
    m.push_back(4);
    m.push_back(0);
    for (auto& pt : ring) {
        uint8_t b[4];
        put16(b, pt[0]);
        put16(b + 2, pt[1]);
        m.insert(m.end(), b, b + 4);
    }
    p32(48 + 8, tileOffset);
    p32(48 + 12, uint32_t(m.size()) - tileOffset);
    // tile (0, 0): all land, no geometry
    p32(48 + 4, 0x80000000u);
    // one place and one airport
    const uint32_t places = uint32_t(m.size());
    m.resize(m.size() + 56, 0);
    put32(&m[places], uint32_t(int32_t(0)));
    put32(&m[places + 4], uint32_t(int32_t(9000000)));
    m[places + 8] = 0;
    std::memcpy(&m[places + 10], "CENTRO", 6);
    const uint32_t airports = uint32_t(m.size());
    m.resize(m.size() + 16, 0);
    put32(&m[airports + 4], uint32_t(int32_t(9500000)));
    m[airports + 8] = 2;
    std::memcpy(&m[airports + 9], "XYZ", 3);
    p32(8, places);
    p32(12, 1);
    p32(16, airports);
    p32(20, 1);
    p32(24, uint32_t(m.size()));
    return m;
}

// The list of the files to download: what a line must have to count, what is
// skipped, and how the device tells a file it has from one it must fetch.
static void testDataList() {
    const char list[] =
        "pocket-radar-data 1\r\n"
        "# name format size crc32 url\n"
        "\n"
        "basemap.prmap 2 22269652 f7976dcb https://example.org/a/basemap.prmap\n"
        "basemap.prmap 3 30000000 0000beef https://example.org/b/basemap.prmap and more, some day\n"
        "aircraft.pracf 1 4000000 00c0ffee http://example.org/aircraft.pracf\r\n"
        "bad/name 1 10 00000001 https://example.org/x\n"         // a name that could leave the folder
        "short.bin 1 10 1234 https://example.org/x\n"            // a checksum of four digits
        "nosize.bin 1 0 00000001 https://example.org/x\n"
        "big.bin 1 4294967296 00000001 https://example.org/x\n"  // more than a card file can be
        "ftp.bin 1 10 00000001 ftp://example.org/x\n"
        "cut.bin 1 10 00000001\n"
        "last.bin 7 1 ffffffff https://example.org/last";         // no end of line
    DataEntry e[8];
    const int n = parseDataList(list, sizeof list - 1, e, 8);
    CHECK(n == 4);
    CHECK(std::strcmp(e[0].name, "basemap.prmap") == 0 && e[0].format == 2 && e[0].size == 22269652 && e[0].crc == 0xf7976dcb);
    CHECK(std::strcmp(e[0].url, "https://example.org/a/basemap.prmap") == 0);
    CHECK(e[1].format == 3 && std::strcmp(e[1].url, "https://example.org/b/basemap.prmap") == 0);  // the rest of the line is for later
    CHECK(std::strcmp(e[2].name, "aircraft.pracf") == 0 && std::strncmp(e[2].url, "http://", 7) == 0);
    CHECK(std::strcmp(e[3].name, "last.bin") == 0 && e[3].size == 1 && e[3].crc == 0xffffffff);
    CHECK(parseDataList(list, sizeof list - 1, e, 2) == 2);  // no more than there is room for

    // Each firmware takes the file in the format it reads, and none when there is not one.
    const DataEntry* map = pickData(e, n, "basemap.prmap", 2);
    CHECK(map == &e[0]);
    CHECK(pickData(e, n, "basemap.prmap", 3) == &e[1]);
    CHECK(pickData(e, n, "basemap.prmap", 1) == nullptr && pickData(e, n, "terrain.prdem", 1) == nullptr);

    // Not a list: something else at that address, an error page, a list of a kind to come.
    CHECK(parseDataList("", 0, e, 8) == -1);
    CHECK(parseDataList("<html>", 6, e, 8) == -1);
    const char later[] = "pocket-radar-data 2\nbasemap.prmap 2 1 00000001 https://example.org/x\n";
    CHECK(parseDataList(later, sizeof later - 1, e, 8) == -1);
    const char empty[] = "pocket-radar-data 1\n";
    CHECK(parseDataList(empty, sizeof empty - 1, e, 8) == 0);
    // An address too long for its field is not cut into another one.
    std::string longUrl = "pocket-radar-data 1\na.bin 1 1 00000001 https://example.org/" + std::string(kDataUrlMax, 'x') + "\n";
    CHECK(parseDataList(longUrl.c_str(), longUrl.size(), e, 8) == 0);

    // The file the firmware asks for is the map, in the format its reader reads.
    CHECK(std::strcmp(dataFileInfo(DataFile::Map).name, "basemap.prmap") == 0);
    CHECK(dataFileInfo(DataFile::Map).format == kMapFormatVersion);

    // What the device remembers of the files it put on the card.
    DataRecord r[3];
    int count = 0;
    count = rememberData(r, count, 3, "basemap.prmap", 21848992, 0xaa76d01e);
    count = rememberData(r, count, 3, "aircraft.pracf", 4000000, 0x00c0ffee);
    CHECK(count == 2);
    char text[160];
    const size_t len = formatDataRecords(r, count, text, sizeof text);
    CHECK(len > 0 && std::strcmp(text, "basemap.prmap 21848992 aa76d01e\naircraft.pracf 4000000 00c0ffee\n") == 0);
    DataRecord back[3];
    CHECK(parseDataRecords(text, len, back, 3) == 2);
    CHECK(std::strcmp(back[1].name, "aircraft.pracf") == 0 && back[1].size == 4000000 && back[1].crc == 0x00c0ffee);
    char small[40];
    CHECK(formatDataRecords(r, count, small, sizeof small) == 0);  // no half list
    CHECK(formatDataRecords(r, 0, small, sizeof small) == 0 && small[0] == 0);
    const char junk[] = "basemap.prmap 21848992\n../x 1 00000001\nok.bin 5 0000000a\n";
    CHECK(parseDataRecords(junk, sizeof junk - 1, back, 3) == 1 && std::strcmp(back[0].name, "ok.bin") == 0);

    // The old map is on the card, the list has the new one: by its size, or,
    // should the two be as long, by the checksum the device wrote down.
    CHECK(!dataIsCurrent(*map, -1, r, count));        // no file
    CHECK(!dataIsCurrent(*map, 21848992, r, count));  // the old one
    CHECK(dataIsCurrent(*map, 22269652, r, count));   // as long as the new one, and nothing known against it (copied with a computer)
    count = rememberData(r, count, 3, "basemap.prmap", 22269652, 0x12345678);  // the same name: in its place
    CHECK(count == 2 && !dataIsCurrent(*map, 22269652, r, count));
    count = rememberData(r, count, 3, "basemap.prmap", 22269652, 0xf7976dcb);
    CHECK(count == 2 && dataIsCurrent(*map, 22269652, r, count));
    CHECK(!dataIsCurrent(*map, 22269651, r, count));
    // More files than the list keeps: the first written gives way.
    count = rememberData(r, count, 3, "c.bin", 1, 1);
    count = rememberData(r, count, 3, "d.bin", 2, 2);
    CHECK(count == 3 && std::strcmp(r[0].name, "aircraft.pracf") == 0 && std::strcmp(r[2].name, "d.bin") == 0);
    // A file removed is no longer remembered; one never seen changes nothing.
    uint32_t crc = 0;
    CHECK(recordedCrc(r, count, "c.bin", 1, crc) && crc == 1 && !recordedCrc(r, count, "c.bin", 2, crc));
    count = forgetData(r, count, "c.bin");
    CHECK(count == 2 && std::strcmp(r[1].name, "d.bin") == 0 && !recordedCrc(r, count, "c.bin", 1, crc));
    CHECK(forgetData(r, count, "never.bin") == 2);
}

static void testBasemap() {
    std::vector<uint8_t> bytes = tinyMap();
    MemoryMapSource src(bytes.data(), uint32_t(bytes.size()));
    Basemap map;
    CHECK(map.open(&src));
    CHECK(map.placeCount() == 1 && map.airportCount() == 1);

    std::vector<Color> px(kScreenW * kScreenH, 0);
    Canvas c(px.data(), kScreenW, kScreenH);
    MapStyle style;
    View v;
    v.center = {0, 90};  // middle of the land square
    v.widthKm = 600;
    map.render(c, v, style);
    CHECK(px[v.cy * kScreenW + v.cx] == style.land);

    v.center = {0, 10};  // inside the tile but outside the square: water
    map.render(c, v, style);
    CHECK(px[v.cy * kScreenW + v.cx] == style.water);

    v.center = {0, -90};  // the all-land tile
    map.render(c, v, style);
    CHECK(px[v.cy * kScreenW + v.cx] == style.land);
    CHECK(px[0] == style.land && px[kScreenW * kScreenH - 1] == style.land);

    // The edge of the square falls exactly on the tile boundary maths: no gaps, no stripes.
    v.center = {0, 45};  // west edge of the square (lon 45)
    map.render(c, v, style);
    CHECK(px[v.cy * kScreenW + v.cx - 3] == style.water);
    CHECK(px[v.cy * kScreenW + v.cx + 3] == style.land);

    // Across the antimeridian the two tiles meet without a seam.
    v.center = {0, 180};
    map.render(c, v, style);
    CHECK(px[v.cy * kScreenW + v.cx + 10] == style.land);  // lon > 180 wraps into the all-land tile

    // Labels are drawn only when they fit and never crash at the borders.
    v.center = {0, 90};
    map.renderLabels(c, v, style);

    // Corrupt files are refused instead of read out of bounds.
    std::vector<uint8_t> bad = bytes;
    bad[0] = 'X';
    MemoryMapSource badSrc(bad.data(), uint32_t(bad.size()));
    Basemap badMap;
    CHECK(!badMap.open(&badSrc));
    MemoryMapSource shortSrc(bytes.data(), uint32_t(bytes.size() - 8));
    CHECK(!badMap.open(&shortSrc));
    std::vector<uint8_t> hugeIndex = bytes;
    put32(&hugeIndex[44], 0x7FFFFFF0u);
    MemoryMapSource hugeSrc(hugeIndex.data(), uint32_t(hugeIndex.size()));
    CHECK(!badMap.open(&hugeSrc));
}

// A map of the kind made for the SD card: a wide level like tinyMap's and a
// close one whose single tile of land carries roads, a railway, towns and
// airfields. `towns` extra towns are added on a grid, the more important the
// lower their number. `broken` appends an element that claims more points
// than the tile holds. `runways` adds an airfield's worth of them away from
// everything else, around the point (200, 200) from the middle of the tile:
// a long one, a medium one, a short one, a long one the tile's edge would have
// cut (its second point is not an end), and two airfields, one among them.
static std::vector<uint8_t> detailedMap(int towns = 0, bool broken = false, bool runways = false) {
    std::vector<uint8_t> m(32 + 2 * 16 + 2 * 2 * 8, 0);
    auto p16 = [&](size_t at, uint16_t v) { put16(&m[at], v); };
    auto p32 = [&](size_t at, uint32_t v) { put32(&m[at], v); };
    std::memcpy(&m[0], "PRBM", 4);
    p16(4, 2);
    p16(6, 2);
    for (int lod = 0; lod < 2; ++lod) {
        const size_t e = 32 + size_t(lod) * 16;
        p16(e, 18000);
        p16(e + 2, 2);
        p16(e + 4, 1);
        p16(e + 6, lod == 1 ? 1 : 0);        // the close level carries its own names
        p32(e + 8, lod == 0 ? 1000 : 0);     // wide level down to 1 km per pixel
        p32(e + 12, uint32_t(64 + lod * 16));
    }
    for (size_t entry = 64; entry < 96; entry += 8) p32(entry + 4, 0x80000000u);  // all land

    const uint32_t tile = uint32_t(m.size());
    auto element = [&](uint8_t type, uint8_t rank, uint16_t points) {
        m.push_back(type);
        m.push_back(rank);
        m.push_back(uint8_t(points));
        m.push_back(uint8_t(points >> 8));
    };
    auto point = [&](int du, int dv) {  // relative to the middle of the tile
        uint8_t b[4];
        put16(b, uint16_t(32768 + du));
        put16(b + 2, uint16_t(32768 + dv));
        m.insert(m.end(), b, b + 4);
    };
    // A name, and after a zero the Italian one when the place has another.
    auto named = [&](MapFeature type, uint8_t rank, int du, int dv, const char* text, const char* italian = nullptr) {
        std::string names = text;
        if (italian) names += std::string(1, '\0') + italian;
        const size_t len = names.size(), padded = (len + 3) / 4 * 4;
        element(uint8_t(type), rank, uint16_t(1 + padded / 4));
        point(du, dv);
        m.insert(m.end(), names.begin(), names.end());
        m.resize(m.size() + padded - len, 0);
    };
    auto line = [&](MapFeature type, uint8_t rank, int dv) {
        element(uint8_t(type), rank, 2);
        point(-30, dv);
        point(30, dv);
    };
    line(MapFeature::RailLine, 0, 20);
    line(MapFeature::RoadLine, 2, -20);
    line(MapFeature::RoadLine, 0, -30);
    element(99, 0, 1);  // a type from the future
    point(0, 0);
    named(MapFeature::AirfieldCode, 6, 16, 4, "LIXX");
    named(MapFeature::AirfieldCode, 10, -16, -6, "LIYY");
    named(MapFeature::TownName, 100, 10, -8, "TOWN", "PAESE");
    named(MapFeature::TownName, 150, -14, 10, "ALTRO");
    element(uint8_t(MapFeature::TownName), 1, 1);  // a town without a name: ignored
    point(5, 5);
    named(MapFeature::TownName, 2, 0, 30, "UNNOMECHENONFINISCEPIUEVAOLTREILBORDODELLOSCHERMO");
    for (int i = 0; i < towns; ++i) {
        char name[16];
        std::snprintf(name, sizeof name, "T%02d", i);
        named(MapFeature::TownName, uint8_t(10 + i), (i % 5 - 2) * 12, 34 - (i / 5) * 9, name);
    }
    if (runways) {
        auto runway = [&](uint8_t importance, int du0, int dv0, int du1, int dv1) {
            element(uint8_t(MapFeature::RunwayLine), importance, 2);
            point(du0, dv0);
            point(du1, dv1);
        };
        runway(0 | 0xC0, 190, 200, 210, 200);
        runway(1 | 0xC0, 200, 180, 200, 190);
        runway(2 | 0xC0, 220, 212, 226, 212);
        runway(0 | 0x40, 176, 230, 186, 230);
        element(uint8_t(MapFeature::RunwayLine), 0 | 0xC0, 3);  // not a runway as this reader knows them: left out
        point(190, 220);
        point(200, 220);
        point(210, 222);
        named(MapFeature::AirfieldCode, 6, 200, 206, "LIRW");
        named(MapFeature::AirfieldCode, 6, 215, 185, "LIFA");
        // Another airport, far from those: its apron with a terminal on it, a
        // taxiway, and a runway that says how wide it is (75 m).
        element(uint8_t(MapFeature::ApronRing), 0, 4);
        point(150, 160);
        point(160, 160);
        point(160, 166);
        point(150, 166);
        element(uint8_t(MapFeature::TerminalRing), 0, 4);
        point(152, 161);
        point(156, 161);
        point(156, 163);
        point(152, 163);
        element(uint8_t(MapFeature::TaxiwayLine), 0, 2);
        point(150, 168);
        point(160, 168);
        runway(1 | (15 << 2) | 0xC0, 150, 172, 160, 172);
    }
    if (broken) {
        element(uint8_t(MapFeature::TownName), 0, 60000);
        point(0, 0);
    }
    p32(64 + 16 + 8, tile);  // close level, tile (1, 0)
    p32(64 + 16 + 12, (uint32_t(m.size()) - tile) | 0x80000000u);

    // The world's lists: a city with two names, and an airport known by its ICAO code only.
    const uint32_t places = uint32_t(m.size());
    m.resize(m.size() + 56, 0);
    put32(&m[places], uint32_t(int32_t(-3000)));       // lat -0.03
    put32(&m[places + 4], uint32_t(int32_t(9003000)));  // lon 90.03
    std::memcpy(&m[places + 10], "CENTRE\0CENTRO", 13);
    const uint32_t airports = uint32_t(m.size());
    m.resize(m.size() + 16, 0);
    put32(&m[airports], uint32_t(int32_t(3000)));
    put32(&m[airports + 4], uint32_t(int32_t(8996000)));
    m[airports + 8] = 2;
    std::memcpy(&m[airports + 12], "LIAB", 4);
    p32(8, places);
    p32(12, 1);
    p32(16, airports);
    p32(20, 1);
    p32(24, uint32_t(m.size()));
    return m;
}

static void testDetailedMap() {
    const std::vector<uint8_t> bytes = detailedMap();
    MemoryMapSource src(bytes.data(), uint32_t(bytes.size()));
    Basemap map;
    CHECK(map.open(&src));
    CHECK(map.detailed());
    {
        const std::vector<uint8_t> plain = tinyMap();
        MemoryMapSource plainSrc(plain.data(), uint32_t(plain.size()));
        Basemap plainMap;
        CHECK(plainMap.open(&plainSrc) && !plainMap.detailed());
    }

    std::vector<Color> px(kScreenW * kScreenH, 0);
    Canvas c(px.data(), kScreenW, kScreenH);
    MapStyle style;
    View v;
    v.center = {0, 90};  // the middle of the tile
    v.widthKm = 20;      // close: the level with roads and names
    // Where a point of the tile falls on the screen, and whether a colour is there.
    const double unit = 180.0 / 65535.0;
    auto at = [&](int du, int dv, int& x, int& y) {
        float fx, fy;
        v.toScreen({-dv * unit, 90 + du * unit}, fx, fy);
        x = int(std::lround(fx));
        y = int(std::lround(fy));
    };
    auto near = [&](int du, int dv, Color col) {
        int x, y;
        at(du, dv, x, y);
        for (int yy = y - 2; yy <= y + 2; ++yy) {
            for (int xx = x - 2; xx <= x + 2; ++xx) {
                if (xx >= 0 && yy >= 0 && xx < kScreenW && yy < kScreenH && px[yy * kScreenW + xx] == col) return true;
            }
        }
        return false;
    };
    auto labelled = [&](int du, int dv) {
        int x, y;
        at(du, dv, x, y);
        return !map.labelAreaFree(x, y, x + 1, y + 1);
    };

    // Roads and railways appear only when the style asks for them.
    map.render(c, v, style);
    CHECK(px[v.cy * kScreenW + v.cx] == style.land);
    CHECK(!near(0, -30, style.motorway) && !near(0, -20, style.road) && !near(0, 20, style.rail));
    style.maxRoadRank = 0;
    map.render(c, v, style);
    CHECK(near(0, -30, style.motorway) && !near(0, -20, style.road) && !near(0, 20, style.rail));
    style.maxRoadRank = 2;
    style.showRail = true;
    map.render(c, v, style);
    CHECK(near(0, -30, style.motorway) && near(0, -20, style.road) && near(0, 20, style.rail));
    CHECK(!near(40, -30, style.motorway));  // the line ends where the data ends

    // Close up the names come from the tile: towns and the airfields within the
    // rank of this zoom; the world's city list stays out, its airports stay in.
    style.maxAirportRank = 6;
    style.maxPlaceRank = 10;
    map.render(c, v, style);
    map.renderLabels(c, v, style);
    CHECK(labelled(10, -8) && labelled(-14, 10));   // TOWN, ALTRO
    CHECK(labelled(16, 4) && !labelled(-16, -6));   // LIXX yes, LIYY (rank 10) not yet
    CHECK(!labelled(5, 5));                         // the town without a name
    int cx, cy;
    {
        float fx, fy;
        v.toScreen({-0.03, 90.03}, fx, fy);
        cx = int(std::lround(fx));
        cy = int(std::lround(fy));
        CHECK(map.labelAreaFree(cx, cy, cx + 1, cy + 1));  // CENTRE: not from the world's list here
        v.toScreen({0.03, 89.96}, fx, fy);
        CHECK(!map.labelAreaFree(int(std::lround(fx)), int(std::lround(fy)), int(std::lround(fx)) + 1,
                                 int(std::lround(fy)) + 1));  // LIAB: an airport with no IATA code shows the ICAO one
    }
    style.maxAirportRank = 10;
    map.renderLabels(c, v, style);
    CHECK(labelled(16, 4) && labelled(-16, -6));

    // From far away the wide level is used: no roads, and the world's lists of
    // cities and airports, in one queue with the more important first. A city
    // and an airport next to each other do not both fit: the airport LIAB
    // ranks 2, so the city CENTRE wins when it ranks 2 or less.
    v.widthKm = 600;
    map.render(c, v, style);
    map.renderLabels(c, v, style);
    CHECK(px[20 * kScreenW + 20] == style.land);
    {
        float fx, fy;
        v.toScreen({-0.03, 90.03}, fx, fy);
        CHECK(!map.labelAreaFree(int(std::lround(fx)), int(std::lround(fy)), int(std::lround(fx)) + 1,
                                 int(std::lround(fy)) + 1));
        auto shown = [&](uint8_t cityRank) {
            std::vector<uint8_t> m = bytes;
            const uint32_t places = uint32_t(m[8]) | uint32_t(m[9]) << 8 | uint32_t(m[10]) << 16 | uint32_t(m[11]) << 24;
            m[places + 8] = cityRank;
            MemoryMapSource s(m.data(), uint32_t(m.size()));
            Basemap ranked;
            CHECK(ranked.open(&s));
            std::vector<TextBox> texts;
            c.traceText(&texts);
            ranked.renderLabels(c, v, style);
            c.traceText(nullptr);
            std::string names;
            for (const TextBox& t : texts) {
                if (names.find(t.text) == std::string::npos) names += t.text + " ";  // halo and text: once
            }
            return names;
        };
        CHECK(shown(0) == "CENTRE ");
        CHECK(shown(2) == "CENTRE ");  // the same rank: the city
        CHECK(shown(3) == "LIAB ");
    }

    // Each place writes its name in the style's language; one with a single
    // name writes it in both. The same for the world's list, from far away.
    // A name longer than a map may hold is left out, not cut.
    {
        std::vector<TextBox> texts;
        auto drawn = [&](const char* name) {
            for (const TextBox& t : texts) {
                if (t.text.compare(0, std::strlen(name), name) == 0) return true;
            }
            return false;
        };
        c.traceText(&texts);
        v.widthKm = 20;
        map.renderLabels(c, v, style);
        CHECK(drawn("TOWN") && !drawn("PAESE") && drawn("ALTRO") && !drawn("UNNOME"));
        texts.clear();
        style.language = Language::Italian;
        map.renderLabels(c, v, style);
        CHECK(drawn("PAESE") && !drawn("TOWN") && drawn("ALTRO"));
        texts.clear();
        v.widthKm = 600;
        map.renderLabels(c, v, style);
        CHECK(drawn("CENTRO") && !drawn("CENTRE"));
        texts.clear();
        style.language = Language::English;
        map.renderLabels(c, v, style);
        CHECK(drawn("CENTRE") && !drawn("CENTRO"));
        c.traceText(nullptr);
    }

    // The name for a place made where the view is: of the towns or cities the
    // view shows, the nearest to the middle, in the style's language.
    {
        char name[Place::kNameMax + 1];
        v.widthKm = 20;  // the towns of the close level: TOWN is nearer the middle than ALTRO
        CHECK(map.nearestName(c, v, style, name, sizeof name) && !std::strcmp(name, "TOWN"));
        style.language = Language::Italian;
        CHECK(map.nearestName(c, v, style, name, sizeof name) && !std::strcmp(name, "PAESE"));
        style.language = Language::English;
        View off = v;
        off.center = {-10 * unit, 90 - 14 * unit};  // over ALTRO
        CHECK(map.nearestName(c, off, style, name, sizeof name) && !std::strcmp(name, "ALTRO"));
        CHECK(map.nearestName(c, v, style, name, 4) && !std::strcmp(name, "TOW"));  // cut to the room given
        v.widthKm = 600;  // the world's list
        CHECK(map.nearestName(c, v, style, name, sizeof name) && !std::strcmp(name, "CENTRE"));
        style.maxPlaceRank = -1;  // a view that shows no city
        CHECK(!map.nearestName(c, v, style, name, sizeof name));
        style.maxPlaceRank = MapStyle().maxPlaceRank;
        v.widthKm = 20;
    }

    // Many towns in view: at most six names, and they are the most important.
    {
        const std::vector<uint8_t> many = detailedMap(30);
        MemoryMapSource manySrc(many.data(), uint32_t(many.size()));
        Basemap manyMap;
        CHECK(manyMap.open(&manySrc));
        v.widthKm = 20;
        manyMap.render(c, v, style);
        manyMap.renderLabels(c, v, style);
        int shown = 0, firstSix = 0;
        for (int i = 0; i < 30; ++i) {
            int x, y;
            at((i % 5 - 2) * 12, 34 - (i / 5) * 9, x, y);
            const bool on = !manyMap.labelAreaFree(x, y, x + 1, y + 1);
            shown += on;
            if (i < 6) firstSix += on;
        }
        // (A name written next to its own town can also cover the place of a
        // neighbour, which then counts as taken: hence "about six".)
        CHECK(shown >= 5 && shown <= 8);
        CHECK(firstSix >= 5);
    }

    // An element that runs past the end of its tile stops the reading there,
    // and what came before it is still drawn.
    {
        const std::vector<uint8_t> bad = detailedMap(0, true);
        MemoryMapSource badSrc(bad.data(), uint32_t(bad.size()));
        Basemap badMap;
        CHECK(badMap.open(&badSrc));
        badMap.render(c, v, style);
        badMap.renderLabels(c, v, style);
        CHECK(near(0, -30, style.motorway));
        int x, y;
        at(10, -8, x, y);
        CHECK(!badMap.labelAreaFree(x, y, x + 1, y + 1));
        // A tile that the index places beyond the end of the file: skipped.
        std::vector<uint8_t> lost = detailedMap();
        put32(&lost[64 + 16 + 8], uint32_t(lost.size()) - 4);
        MemoryMapSource lostSrc(lost.data(), uint32_t(lost.size()));
        Basemap lostMap;
        CHECK(lostMap.open(&lostSrc));
        lostMap.render(c, v, style);
        lostMap.renderLabels(c, v, style);
        CHECK(px[v.cy * kScreenW + v.cx] == style.land);
    }

    // The same picture through a file and its cache.
    {
        const char* path = "pr_test_detailed.tmp";
        FILE* f = std::fopen(path, "wb");
        CHECK(f != nullptr);
        if (f) {
            std::fwrite(bytes.data(), 1, bytes.size(), f);
            std::fclose(f);
            FileMapSource file;
            Basemap fileMap;
            CHECK(file.open(path) && fileMap.open(&file));
            std::vector<Color> pb(kScreenW * kScreenH, 1);
            Canvas cb(pb.data(), kScreenW, kScreenH);
            v.widthKm = 20;
            map.render(c, v, style);
            map.renderLabels(c, v, style);
            const uint32_t before = file.fileReads();
            fileMap.render(cb, v, style);
            const uint32_t afterDrawing = file.fileReads();
            fileMap.renderLabels(cb, v, style);
            CHECK(px == pb);
            CHECK(afterDrawing > before || before > 0);
            CHECK(file.fileReads() == afterDrawing);  // the names cost no further access to the file
            std::remove(path);
        }
    }
}

// The same map through a file and a cache must give the same bytes and the
// same picture as the map in memory.
static void testMapFile() {
    const char* path = "pr_test_map.tmp";
    std::vector<uint8_t> bytes(300 * 1000 + 123);
    uint32_t seed = 12345;
    auto rnd = [&]() { return seed = seed * 1664525u + 1013904223u; };
    for (uint8_t& b : bytes) b = uint8_t(rnd() >> 24);
    {
        FILE* f = std::fopen(path, "wb");
        CHECK(f != nullptr);
        if (!f) return;
        std::fwrite(bytes.data(), 1, bytes.size(), f);
        std::fclose(f);
    }
    {
        FileMapSource src(32 * 1024, 64 * 1024);  // small on purpose: pieces get thrown away
        CHECK(!src.read(0, 8));                   // nothing open yet
        CHECK(src.open(path));
        CHECK(src.size() == bytes.size());
        src.keep(1000, 50000);
        src.keep(100000, 50000);                  // over the allowance: ignored, still readable
        bool same = true;
        for (int i = 0; i < 3000 && same; ++i) {
            const uint32_t len = 1 + (rnd() >> 8) % (i % 7 == 0 ? 40000 : 600);
            const uint32_t off = (rnd() >> 4) % uint32_t(bytes.size() - len + 1);
            const uint8_t* got = src.read(off, len);
            same = got && std::memcmp(got, bytes.data() + off, len) == 0;
        }
        CHECK(same);
        CHECK(src.bytesInMemory() <= 32 * 1024 + 64 * 1024 + 40000);  // one piece may exceed the allowance
        const uint8_t* tail = src.read(uint32_t(bytes.size()) - 5, 5);  // the last, short block
        CHECK(tail && std::memcmp(tail, bytes.data() + bytes.size() - 5, 5) == 0);
        CHECK(!src.read(uint32_t(bytes.size()) - 4, 5));              // past the end
        CHECK(!src.read(0xFFFFFFF0u, 0x20));                          // offset + length wraps around
        // Kept ranges and repeated reads cost no access to the file.
        const uint32_t before = src.fileReads();
        CHECK(src.read(1000, 50000) && src.read(30000, 8) && src.read(30000, 8));
        CHECK(src.fileReads() == before);

        // The card goes away: one failure, then nothing more is asked of it.
        src.close();
        CHECK(src.failed() && !src.read(0, 8) && src.bytesInMemory() == 0);
        CHECK(src.reopen() && !src.failed());
        const uint8_t* again = src.read(77, 9);
        CHECK(again && std::memcmp(again, bytes.data() + 77, 9) == 0);
    }
    {
        // A short read takes its whole block, and the two it lies across when
        // it crosses from one to the next: never a small piece of its own.
        const uint32_t block = 8192, tail = uint32_t(bytes.size()) % block;
        FileMapSource src(256 * 1024, 0);
        CHECK(src.open(path) && src.read(77, 9));
        CHECK(src.fileBytes() == block && src.bytesInMemory() == block);
        const uint8_t* across = src.read(3 * block - 100, 700);
        CHECK(across && std::memcmp(across, bytes.data() + 3 * block - 100, 700) == 0);
        CHECK(src.fileBytes() == 3 * block && src.bytesInMemory() == 3 * block);
        const uint32_t reads = src.fileReads();
        CHECK(src.read(2 * block + 5, 10) && src.read(3 * block + 5, 10) && src.read(3 * block - 3, 6));  // all inside it
        CHECK(src.fileReads() == reads);
        // ... and at the end of the file, what there is of them.
        const uint32_t last = uint32_t(bytes.size()) - tail;
        const uint8_t* end = src.read(last - 10, 20);
        CHECK(tail != 0 && end && std::memcmp(end, bytes.data() + last - 10, 20) == 0);
        CHECK(src.bytesInMemory() == 3 * block + block + tail);
    }

    // A real map, small: the same picture from memory and from the file.
    const std::vector<uint8_t> map = tinyMap();
    {
        FILE* f = std::fopen(path, "wb");
        std::fwrite(map.data(), 1, map.size(), f);
        std::fclose(f);
    }
    {
        MemoryMapSource mem(map.data(), uint32_t(map.size()));
        FileMapSource file;
        CHECK(file.open(path));
        Basemap a, b;
        CHECK(a.open(&mem) && b.open(&file));
        std::vector<Color> pa(kScreenW * kScreenH, 0), pb(kScreenW * kScreenH, 1);
        Canvas ca(pa.data(), kScreenW, kScreenH), cb(pb.data(), kScreenW, kScreenH);
        MapStyle style;
        View v;
        v.widthKm = 600;
        bool same = true;
        for (double lon : {90.0, 45.0, 180.0, -90.0, 10.0}) {
            v.center = {0, lon};
            a.render(ca, v, style);
            a.renderLabels(ca, v, style);
            b.render(cb, v, style);
            b.renderLabels(cb, v, style);
            same = same && pa == pb;
        }
        CHECK(same);
        // The file disappears under an open map: water instead of a crash.
        file.close();
        b.render(cb, v, style);
        CHECK(pb[0] == style.water);
    }
    std::remove(path);
    FileMapSource gone;
    CHECK(!gone.open(path) && gone.failed());

    // With the real map at hand (PR_TEST_MAP=out/basemap.prmap) compare a tour of the world.
    if (const char* real = std::getenv("PR_TEST_MAP")) {
        std::vector<uint8_t> all;
        if (FILE* f = std::fopen(real, "rb")) {
            uint8_t buf[65536];
            size_t n;
            while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) all.insert(all.end(), buf, buf + n);
            std::fclose(f);
        }
        MemoryMapSource mem(all.data(), uint32_t(all.size()));
        FileMapSource file(256 * 1024);
        Basemap a, b;
        CHECK(file.open(real) && a.open(&mem) && b.open(&file));
        std::vector<Color> pa(kScreenW * kScreenH, 0), pb(kScreenW * kScreenH, 1);
        Canvas ca(pa.data(), kScreenW, kScreenH), cb(pb.data(), kScreenW, kScreenH);
        MapStyle style;
        style.maxRoadRank = 2;  // everything a detailed map may hold
        style.showRail = true;
        style.maxAirportRank = 10;
        style.maxPlaceRank = 10;
        View v;
        int different = 0, views = 0;
        for (double width : {20.0, 80.0, 320.0, 1280.0, 5000.0}) {
            for (int i = 0; i < 40; ++i) {
                v.widthKm = float(width);
                v.center = {double(int(rnd() >> 8) % 140 - 70), double(int(rnd() >> 8) % 360 - 180)};
                a.render(ca, v, style);
                a.renderLabels(ca, v, style);
                b.render(cb, v, style);
                b.renderLabels(cb, v, style);
                different += pa != pb;
                ++views;
            }
        }
        CHECK(different == 0);
        std::printf("real map: %d views compared, %u reads of the file, %u KB in memory\n", views,
                    unsigned(file.fileReads()), unsigned(file.bytesInMemory() / 1024));
    }
}

// ------------------------------------------------------------------- ui ------

struct RecordingHost : Host {
    int viewChanges = 0, saves = 0, powerOffs = 0, updates = 0, soundPreviews = 0;
    int overheads = 0, emergencies = 0;
    int ejects = 0, mounts = 0, formats = 0, dataChecks = 0, dataGets = 0;
    void alert(Alert kind) override { ++(kind == Alert::Emergency ? emergencies : overheads); }
    void installUpdate() override { ++updates; }
    void cardEject() override { ++ejects; }
    void cardMount() override { ++mounts; }
    void cardFormat() override { ++formats; }
    void cardCheckData() override { ++dataChecks; }
    void cardGetData() override { ++dataGets; }
    void soundPreview() override { ++soundPreviews; }
    int backlight = -1;
    std::string route;
    void viewChanged() override { ++viewChanges; }
    void settingsChanged() override { ++saves; }
    void powerOff() override { ++powerOffs; }
    void setBacklight(uint8_t pct) override { backlight = pct; }
    void requestRoute(const char* cs) override { route = cs; }
};

static void testUi() {
    Settings s;
    s.setDefaults();
    s.zoom = 2;
    Traffic t;
    RouteCache routes;
    RecordingHost host;
    Ui ui(s, t, routes, nullptr, host);
    std::vector<Color> px(kScreenW * kScreenH, 0);
    Canvas fb(px.data(), kScreenW, kScreenH);
    Status st;
    st.link = LinkKind::Wifi;
    st.hasData = true;
    st.version = "test";
    uint32_t now = 1000;

    const LatLon home = s.places[0].pos;
    t.beginSnapshot();
    Aircraft nearA = plane(0xA1, home.lat + 0.1, home.lon, 400, 90);
    std::strcpy(nearA.callsign, "NEAR1");
    Aircraft farA = plane(0xA2, home.lat + 0.3, home.lon + 0.2, 400, 180);
    std::strcpy(farA.callsign, "FAR2");
    Aircraft away = plane(0xA3, home.lat + 8, home.lon, 400, 0);  // well outside the view
    Aircraft ground = plane(0xA4, home.lat - 0.05, home.lon, 5, 0);
    ground.onGround = true;
    t.add(nearA, 0);
    t.add(farA, 0);
    t.add(away, 0);
    t.add(ground, 0);
    t.endSnapshot();

    ui.render(fb, st, now);
    CHECK(ui.screen() == Ui::Screen::Map && ui.selected() == 0);

    // Zoom keys move the view and ask for new data; limits hold.
    ui.key(Key::Right, now += 100);
    CHECK(s.zoom == 3 && host.viewChanges == 1 && host.saves == 1);
    for (int i = 0; i < 10; ++i) ui.key(Key::Right, now += 100);
    CHECK(s.zoom == kZoomCount - 1);
    for (int i = 0; i < 10; ++i) ui.key(Key::Left, now += 100);
    CHECK(s.zoom == 0);
    s.zoom = 2;
    ui.invalidate();

    // OK selects the nearest aircraft and asks for its route once.
    ui.key(Key::Ok, now += 100);
    CHECK(ui.selected() == 0xA4 || ui.selected() == 0xA1);
    s.filter = Filter::Airborne;
    ui.key(Key::OkLong, now += 100);  // deselect
    CHECK(ui.selected() == 0);
    ui.key(Key::Ok, now += 100);
    CHECK(ui.selected() == 0xA1);
    CHECK(host.route == "NEAR1");
    ui.key(Key::Right, now += 100);
    CHECK(ui.selected() == 0xA2);
    ui.key(Key::Right, now += 100);
    CHECK(ui.selected() == 0xA1);  // wraps; the far-away aircraft is not offered
    ui.key(Key::Ok, now += 100);
    CHECK(ui.screen() == Ui::Screen::Detail);
    ui.render(fb, st, now);
    // The pages are about this aircraft: the side keys choose no other, and
    // with one page only they change nothing.
    ui.key(Key::Right, now += 100);
    ui.key(Key::Left, now += 100);
    ui.key(Key::Left, now += 100);
    CHECK(ui.screen() == Ui::Screen::Detail && ui.selected() == 0xA1);
    ui.key(Key::Ok, now += 100);  // back to the map, still chosen: it is in the picture
    CHECK(ui.screen() == Ui::Screen::Map && ui.selected() == 0xA1);
    // One that flew out of the picture while its page was open keeps the page,
    // and cannot stay selected on the map.
    ui.key(Key::Ok, now += 100);
    auto fly = [&](const Aircraft& first) {
        t.beginSnapshot();
        t.add(first, 0);
        t.add(farA, 0);
        t.add(away, 0);
        t.add(ground, 0);
        t.endSnapshot();
    };
    Aircraft flownOff = nearA;
    flownOff.pos = away.pos;
    fly(flownOff);
    ui.render(fb, st, now += 100);
    CHECK(ui.screen() == Ui::Screen::Detail && ui.selected() == 0xA1);
    ui.key(Key::Ok, now += 100);
    CHECK(ui.screen() == Ui::Screen::Map && ui.selected() == 0);
    fly(nearA);

    // The selection follows the data: when the aircraft disappears, so does it.
    ui.key(Key::Ok, now += 100);
    CHECK(ui.selected() == 0xA1);
    t.beginSnapshot();
    t.add(farA, 0);
    t.endSnapshot();
    ui.render(fb, st, now);
    CHECK(ui.selected() == 0);

    // Menu: place cycling, brightness, filter, info, power off.
    ui.key(Key::OkLong, now += 100);
    CHECK(ui.screen() == Ui::Screen::Menu);
    ui.render(fb, st, now);
    s.placeCount = 2;
    std::strcpy(s.places[1].name, "LAVORO");
    s.places[1].pos = {45.46, 9.19};
    const int before = host.viewChanges;
    ui.key(Key::Ok, now += 100);
    CHECK(s.activePlace == 1 && host.viewChanges == before + 1);
    ui.key(Key::Ok, now += 100);
    CHECK(s.activePlace == 0);  // no phone: "follow phone" is not offered
    st.phoneConnected = true;
    ui.render(fb, st, now);
    ui.key(Key::Ok, now += 100);
    ui.key(Key::Ok, now += 100);
    CHECK(s.activePlace == Settings::kFollowPhone);
    CHECK_NEAR(ui.center().lat, s.places[0].pos.lat, 1e-9);  // no fix yet: first place
    {
        // The view follows the phone: its aircraft are asked for at the first
        // position, and again for a shift that shows (two pixels), not for less.
        const int asked = host.viewChanges;
        ui.setPhoneLocation({48.85, 2.35});
        CHECK_NEAR(ui.center().lat, 48.85, 1e-9);
        CHECK(host.viewChanges == asked + 1);
        const double pixel = zoomWidthKm(s.zoom) / kScreenW / 111.2;  // degrees of latitude
        ui.setPhoneLocation({48.85 + pixel, 2.35});
        CHECK(host.viewChanges == asked + 1);
        ui.setPhoneLocation({48.85 + 4 * pixel, 2.35});
        CHECK(host.viewChanges == asked + 2);
        ui.setPhoneLocation({48.85, 2.35});
    }
    ui.key(Key::Ok, now += 100);
    CHECK(s.activePlace == 0);

    // Moving the map, from the menu's second row: an arrow from the middle
    // shows where OK takes it, a quarter of the screen away, and the side keys
    // turn the arrow an eighth of a turn.
    {
        s.zoom = 2;
        s.filter = Filter::All;
        ui.key(Key::Right, now += 100);
        ui.key(Key::Ok, now += 100);
        CHECK(ui.screen() == Ui::Screen::Move && !ui.moved());
        ui.render(fb, st, now);
        const LatLon home = ui.here();
        const View start = ui.view();
        const int asked = host.viewChanges;
        const float step = kScreenW / 4.0f;
        float x, y;
        auto turn = [&](Key side, int times) {
            for (int i = 0; i < times; ++i) ui.key(side, now += 100);
        };
        ui.key(Key::Ok, now += 100);  // the arrow starts to the north
        ui.view().toScreen(home, x, y);
        CHECK(ui.moved() && std::fabs(x - start.cx) < 0.01f && std::fabs(y - (start.cy + step)) < 0.01f);
        CHECK(ui.here().lat == home.lat && ui.here().lon == home.lon);  // the place stays where it is
        const LatLon north = ui.center();
        turn(Key::Right, 2);  // east: turning moves nothing, and the zoom is not the side keys' here
        CHECK(ui.center().lat == north.lat && ui.center().lon == north.lon && s.zoom == 2);
        ui.key(Key::Ok, now += 100);
        ui.view().toScreen(home, x, y);
        CHECK(std::fabs(x - (start.cx - step)) < 0.01f && std::fabs(y - (start.cy + step)) < 0.01f);
        ui.render(fb, st, now += 100);
        CHECK(host.viewChanges == asked);      // the keys may go on: nothing is asked for yet
        CHECK(ui.framePeriodMs() <= 900);      // but the frame comes when it is time
        ui.render(fb, st, now += 900);
        CHECK(host.viewChanges == asked + 1);  // the keys rested: the aircraft of the new view
        ui.render(fb, st, now += 1000);
        CHECK(host.viewChanges == asked + 1);  // once
        // Back the same way: over the place again, so not moved any more.
        turn(Key::Left, 4);  // west
        ui.key(Key::Ok, now += 100);
        turn(Key::Left, 2);  // south
        ui.key(Key::Ok, now += 100);
        CHECK(!ui.moved());
        // A diagonal is as long as the others, and the left key turns as far as the right one.
        turn(Key::Left, 3);  // north-east
        ui.key(Key::Ok, now += 100);
        ui.view().toScreen(home, x, y);
        // (a degree of longitude is not as wide further north: hence the fifth of a pixel)
        CHECK(ui.moved() && std::fabs(x - (start.cx - 23)) < 0.2f && std::fabs(y - (start.cy + 23)) < 0.01f);
        CHECK(std::fabs(std::hypot(x - start.cx, y - start.cy) - step) < 0.6f);
        turn(Key::Right, 4);  // south-west
        ui.key(Key::Ok, now += 100);
        CHECK(!ui.moved());
        turn(Key::Right, 8);  // all the way round
        ui.key(Key::Ok, now += 100);
        ui.view().toScreen(home, x, y);
        CHECK(std::fabs(x - (start.cx + 23)) < 0.2f && std::fabs(y - (start.cy - 23)) < 0.01f);
        // OK held: back to the map, and its aircraft asked for without waiting.
        const int before = host.viewChanges;
        ui.key(Key::OkLong, now += 100);
        CHECK(ui.screen() == Ui::Screen::Map && ui.moved() && host.viewChanges == before + 1);
        ui.render(fb, st, now += 2000);
        CHECK(host.viewChanges == before + 1);

        // Both side keys together go straight there from the map, and back:
        // the arrow starts to the north again, and what was chosen is let go.
        t.beginSnapshot();
        t.add(plane(0xD1, ui.center().lat, ui.center().lon + 0.02, 300, 90), 0);
        t.endSnapshot();
        ui.render(fb, st, now += 100);
        ui.key(Key::Ok, now += 100);
        CHECK(ui.selected() == 0xD1);
        ui.key(Key::Sides, now += 100);
        CHECK(ui.screen() == Ui::Screen::Move && ui.selected() == 0);
        const LatLon from = ui.center();
        ui.key(Key::Ok, now += 100);
        CHECK(ui.center().lat > from.lat && ui.center().lon == from.lon);
        ui.key(Key::Sides, now += 100);
        CHECK(ui.screen() == Ui::Screen::Map && host.viewChanges == before + 2);
        ui.key(Key::OkLong, now += 100);  // elsewhere they do nothing: the menu stays
        ui.key(Key::Sides, now += 100);
        CHECK(ui.screen() == Ui::Screen::Menu);
        ui.key(Key::OkLong, now += 100);
        t.beginSnapshot();
        t.endSnapshot();
        ui.render(fb, st, now += 100);

        // Moved away, "overhead" still means over the place.
        const LatLon middle = ui.center();
        Aircraft overMiddle = plane(0xC1, middle.lat, middle.lon, 300, 90);
        overMiddle.altFt = 3000;
        Aircraft overHome = plane(0xC2, home.lat + 0.01, home.lon, 300, 90);
        overHome.altFt = 3000;
        const int overheads = host.overheads;
        t.beginSnapshot();
        t.add(overMiddle, 0);
        t.endSnapshot();
        ui.render(fb, st, now += 100);
        CHECK(host.overheads == overheads);
        t.beginSnapshot();
        t.add(overMiddle, 0);
        t.add(overHome, 0);
        t.endSnapshot();
        ui.render(fb, st, now += 100);
        CHECK(host.overheads == overheads + 1);
        now += 4000;  // the note goes

        // Another setting from outside leaves the map where it is; the place
        // changed, or another one chosen, brings it back.
        s.brightness = 30;
        ui.invalidate();
        CHECK(ui.moved());
        s.places[0].pos.lat += 0.5;
        ui.invalidate();
        CHECK(!ui.moved());
        s.places[0].pos.lat -= 0.5;
        ui.invalidate();
        auto moveEast = [&]() {
            ui.key(Key::OkLong, now += 100);  // the menu
            ui.key(Key::Right, now += 100);   // move the map
            ui.key(Key::Ok, now += 100);
            ui.key(Key::Right, now += 100);
            ui.key(Key::Right, now += 100);   // east
            ui.key(Key::Ok, now += 100);
            ui.key(Key::OkLong, now += 100);  // done
        };
        moveEast();
        CHECK(ui.moved());
        s.activePlace = 1;
        ui.invalidate();
        CHECK(!ui.moved());
        s.activePlace = 0;
        ui.invalidate();

        // Moved away from the phone: its positions move its marker, not the view.
        s.activePlace = Settings::kFollowPhone;
        ui.invalidate();
        moveEast();
        const LatLon moved = ui.center();
        const int fetched = host.viewChanges;
        ui.setPhoneLocation({48.95, 2.45});
        CHECK(host.viewChanges == fetched && ui.center().lat == moved.lat && ui.center().lon == moved.lon);
        CHECK(ui.here().lat == 48.95);
        s.activePlace = 0;
        ui.invalidate();
        CHECK(!ui.moved());

        // The menu's first row says the map was moved, and brings it back: OK held, OK.
        moveEast();
        ui.key(Key::OkLong, now += 100);
        ui.key(Key::Ok, now += 100);
        CHECK(!ui.moved() && s.activePlace == 0 && ui.screen() == Ui::Screen::Menu);
        ui.key(Key::OkLong, now += 100);

        // Kept as a place: named (here without a map) by its coordinates, and
        // chosen, so that the view stays where it is.
        moveEast();
        const LatLon there = ui.center();
        ui.key(Key::OkLong, now += 100);  // the menu, which offers to keep it on its third row
        ui.key(Key::Right, now += 100);
        ui.key(Key::Right, now += 100);
        const int kept = host.saves;
        ui.key(Key::Ok, now += 100);
        CHECK(s.placeCount == 3 && s.activePlace == 2 && !ui.moved() && host.saves == kept + 1);
        CHECK(std::fabs(s.places[2].pos.lat - there.lat) < 1e-5 && std::fabs(s.places[2].pos.lon - there.lon) < 1e-5);
        CHECK(std::fabs(ui.center().lat - there.lat) < 1e-5 && std::fabs(ui.center().lon - there.lon) < 1e-5);
        char coordinates[24];
        std::snprintf(coordinates, sizeof coordinates, "%.2fN %.2fE", there.lat, there.lon);
        CHECK(!std::strcmp(s.places[2].name, coordinates));
        CHECK(ui.screen() == Ui::Screen::Menu && !std::strcmp(ui.toastText(), tr(Str::PlaceSaved)));
        now += 2000;
        ui.key(Key::OkLong, now += 100);

        // Another place has the name this one would get: it takes a number.
        moveEast();
        const LatLon again = ui.center();
        char sameName[24], hadName[24];
        std::snprintf(sameName, sizeof sameName, "%.2fN %.2fE", again.lat, again.lon);
        std::strcpy(hadName, s.places[1].name);
        std::strcpy(s.places[1].name, sameName);
        ui.key(Key::OkLong, now += 100);
        ui.key(Key::Right, now += 100);
        ui.key(Key::Right, now += 100);
        ui.key(Key::Ok, now += 100);
        std::strcat(sameName, " 2");
        CHECK(s.placeCount == 4 && !std::strcmp(s.places[3].name, sameName));
        std::strcpy(s.places[1].name, hadName);
        now += 2000;
        ui.key(Key::OkLong, now += 100);

        // Six places already: a note says there is no room for another.
        s.placeCount = Settings::kMaxPlaces;
        moveEast();
        ui.key(Key::OkLong, now += 100);
        ui.key(Key::Right, now += 100);
        ui.key(Key::Right, now += 100);
        ui.key(Key::Ok, now += 100);
        CHECK(s.placeCount == Settings::kMaxPlaces && ui.moved() && !std::strcmp(ui.toastText(), tr(Str::PlacesFull)));
        now += 2000;

        // As before, for what follows: two places, the first, the menu on "move map".
        s.placeCount = 2;
        s.activePlace = 0;
        ui.invalidate();
        CHECK(!ui.moved());
        ui.key(Key::Left, now += 100);
    }

    // What the map shows is chosen with the map in sight: a strip under it
    // has one thing at a time, the side keys go from one to the next, OK
    // changes it and OK held leaves, to the map.
    ui.key(Key::Right, now += 100);
    ui.key(Key::Ok, now += 100);
    CHECK(ui.screen() == Ui::Screen::Look && !ui.doorOpen());
    {
        const int savesBefore = host.saves, viewsBefore = host.viewChanges;
        s.filter = Filter::All;
        ui.key(Key::Ok, now += 100);     // the filter first
        CHECK(s.filter == Filter::Airborne && host.saves == savesBefore + 1);
        ui.key(Key::Right, now += 100);  // whose path the map draws
        CHECK(s.trails == Trails::Selected);  // as it starts: the selected aircraft's alone
        for (Trails next : {Trails::All, Trails::Radar, Trails::Selected}) {
            ui.key(Key::Ok, now += 100);
            CHECK(s.trails == next);
        }
        ui.key(Key::Right, now += 100);  // the runways
        CHECK(s.runways == Runways::Approach);  // as they start: with the dotted lines aircraft land along
        for (Runways next : {Runways::Off, Runways::On, Runways::Approach}) {
            ui.key(Key::Ok, now += 100);
            CHECK(s.runways == next);
        }
        ui.key(Key::Right, now += 100);  // round to the first, and back to the last
        ui.key(Key::Left, now += 100);
        ui.key(Key::Ok, now += 100);
        CHECK(s.runways == Runways::Off && s.filter == Filter::Airborne);
        ui.key(Key::Ok, now += 100);
        ui.key(Key::Ok, now += 100);
        ui.key(Key::Sides, now += 100);  // moving the map is asked from the map itself
        CHECK(ui.screen() == Ui::Screen::Look && s.runways == Runways::Approach);
        CHECK(host.viewChanges == viewsBefore);  // the same aircraft, shown another way: none to ask for
        ui.key(Key::OkLong, now += 100);
        CHECK(ui.screen() == Ui::Screen::Map && s.zoom == 2);
        ui.key(Key::Right, now += 100);  // the keys are the map's again
        CHECK(s.zoom == 3);
        ui.key(Key::Left, now += 100);
    }
    ui.key(Key::OkLong, now += 100);  // the menu, from its first row
    for (int i = 0; i < 3; ++i) ui.key(Key::Right, now += 100);  // brightness
    s.brightness = 70;
    ui.key(Key::Ok, now += 100);
    CHECK(s.brightness == 100 && host.backlight == 100);
    ui.key(Key::Ok, now += 100);
    CHECK(s.brightness == 30);
    ui.key(Key::Right, now += 100);  // lower the light after a while
    s.dimAfterSec = 30;
    s.screenTimeoutSec = 0;
    for (uint16_t next : {60, 120, 300, 0, 30}) {  // round, with "never" after the longest
        ui.key(Key::Ok, now += 100);
        CHECK(s.dimAfterSec == next);
    }
    s.screenTimeoutSec = 120;        // with a display that rests, only the times before it does
    for (uint16_t next : {60, 0, 30}) {
        ui.key(Key::Ok, now += 100);
        CHECK(s.dimAfterSec == next && s.screenTimeoutSec == 120);
    }
    ui.key(Key::Right, now += 100);  // display sleep
    s.screenTimeoutSec = 0;
    s.dimAfterSec = 300;
    ui.key(Key::Ok, now += 100);     // a minute: the light, which was to wait five, now drops after half of one
    CHECK(s.screenTimeoutSec == 60 && s.dimAfterSec == 30);
    for (uint16_t next : {120, 300, 600, 1200, 0}) {  // longer ones leave it alone
        ui.key(Key::Ok, now += 100);
        CHECK(s.screenTimeoutSec == next && s.dimAfterSec == 30);
    }
    ui.key(Key::Right, now += 100);  // the device off by itself
    s.screenTimeoutSec = 1200;
    s.dimAfterSec = 300;
    ui.key(Key::Ok, now += 100);     // after five minutes: the display rests before that, and the light drops before it does
    CHECK(s.offAfterSec == 300 && s.screenTimeoutSec == 120 && s.dimAfterSec == 60);
    for (uint16_t next : {600, 900, 1200, 1800, 0, 300, 600}) {  // round; longer ones leave the others alone
        ui.key(Key::Ok, now += 100);
        CHECK(s.offAfterSec == next && s.screenTimeoutSec == 120 && s.dimAfterSec == 60);
    }
    ui.key(Key::Left, now += 100);   // the display's rest: only the times before the device goes off (ten minutes)
    for (uint16_t next : {300, 0, 60}) {
        ui.key(Key::Ok, now += 100);
        CHECK(s.screenTimeoutSec == next && s.offAfterSec == 600);
    }
    ui.key(Key::Left, now += 100);   // the light: with a display that never rests, before the device goes off
    s.screenTimeoutSec = 0;
    s.offAfterSec = 300;
    s.dimAfterSec = 60;
    for (uint16_t next : {120, 0, 30}) {
        ui.key(Key::Ok, now += 100);
        CHECK(s.dimAfterSec == next);
    }
    s.offAfterSec = 0;
    ui.key(Key::Right, now += 100);
    ui.key(Key::Right, now += 100);
    ui.key(Key::Right, now += 100);  // units
    s.units = Units::Nautical;
    ui.key(Key::Ok, now += 100);
    CHECK(s.units == Units::Aviation);
    ui.key(Key::Right, now += 100);  // how often the data is asked for
    s.refreshSec = 8;
    ui.key(Key::Ok, now += 100);
    CHECK(s.refreshSec == 15);
    ui.key(Key::Right, now += 100);  // sound
    s.volume = 60;
    ui.key(Key::Ok, now += 100);
    CHECK(s.volume == 100 && host.soundPreviews == 1);
    ui.key(Key::Ok, now += 100);
    CHECK(s.volume == 0);
    ui.render(fb, st, now);          // the list has scrolled: drawn without trouble
    ui.key(Key::Right, now += 100);  // when Bluetooth is on
    CHECK(ui.doorOpen());            // the menu is open: the phone is let in
    s.phoneAlways = false;
    ui.key(Key::Ok, now += 100);
    CHECK(s.phoneAlways);
    ui.key(Key::Ok, now += 100);
    CHECK(!s.phoneAlways);
    ui.key(Key::Right, now += 100);  // the language, which every text follows at once
    CHECK(s.language == Language::English);
    ui.key(Key::Ok, now += 100);
    CHECK(s.language == Language::Italian && !std::strcmp(tr(Str::PowerOff), "SPEGNI"));
    ui.key(Key::Ok, now += 100);
    CHECK(s.language == Language::English && !std::strcmp(tr(Str::PowerOff), "POWER OFF"));
    s.language = Language::Italian;  // as if from the phone: the next frame speaks it
    ui.render(fb, st, now += 100);
    CHECK(language() == Language::Italian);
    s.language = Language::English;
    ui.render(fb, st, now += 100);
    ui.key(Key::Right, now += 100);  // info
    ui.key(Key::Ok, now += 100);
    CHECK(ui.screen() == Ui::Screen::Info);
    CHECK(ui.doorOpen());            // also here the phone is let in
    ui.render(fb, st, now);
    {
        // The line about the phone changes when it comes in.
        std::vector<uint16_t> waiting(fb.data(), fb.data() + kScreenW * kScreenH);
        Status in = st;
        in.phoneConnected = !st.phoneConnected;
        ui.render(fb, in, now += 100);
        CHECK(!std::equal(waiting.begin(), waiting.end(), fb.data()));
    }
    {
        // Under the rows, whose data the map has: there with a map, and only then.
        auto below = [&](bool mapOk) {  // pixels drawn between the last row and the hints
            Status with = st;
            with.mapOk = mapOk;
            ui.render(fb, with, now += 100);
            int n = 0;
            for (int y = 133; y < 147; ++y) {
                for (int x = 0; x < kScreenW; ++x) n += fb.data()[y * kScreenW + x] != fb.data()[133 * kScreenW];
            }
            return n;
        };
        CHECK(below(true) > 40 && below(false) == 0);
        CHECK(std::strstr(tr(Str::MapCredit), "\xC2\xA9 OPENSTREETMAP"));
        setLanguage(Language::Italian);
        CHECK(std::strstr(tr(Str::MapCredit), "\xC2\xA9 OPENSTREETMAP") && below(true) > 40);
        setLanguage(Language::English);
        // The sign is a glyph of its own, in both fonts: not the question mark of an unknown one.
        CHECK(&kFontRegular.find(0xA9) != &kFontRegular.find('?') && &kFontBold.find(0xA9) != &kFontBold.find('?'));
    }
    ui.key(Key::Ok, now += 100);
    CHECK(ui.screen() == Ui::Screen::Menu);
    ui.key(Key::Right, now += 100);  // the card
    ui.key(Key::Ok, now += 100);
    CHECK(ui.screen() == Ui::Screen::Card && ui.doorOpen());
    {
        // Ready: eject it, or format it. Formatting asks for a second OK, soon and on that row.
        st.cardMb = 3780;
        st.cardFreeMb = 3758;
        ui.render(fb, st, now += 100);
        ui.key(Key::Right, now += 100);   // "format"
        ui.key(Key::Ok, now += 100);
        CHECK(host.formats == 0);         // the first OK only asks
        ui.render(fb, st, now += 100);    // "erase everything?"
        ui.key(Key::Ok, now += 6000);     // too late: this one asks again
        CHECK(host.formats == 0);
        ui.key(Key::Ok, now += 100);
        CHECK(host.formats == 1 && std::strcmp(ui.toastText(), tr(Str::CardFormatting)) == 0);
        ui.render(fb, st, now += 100);    // the note is drawn on this screen too
        ui.key(Key::Right, now += 100);   // "format" again (the choices start over after an action)
        ui.key(Key::Ok, now += 100);
        ui.key(Key::Left, now += 100);    // moving away is a "no"...
        ui.key(Key::Right, now += 100);
        ui.key(Key::Ok, now += 100);      // ...so this OK asks again
        CHECK(host.formats == 1);
        ui.key(Key::Left, now += 100);    // "eject"
        ui.key(Key::Ok, now += 100);
        CHECK(host.ejects == 1 && host.formats == 1);
        // Ejected: it can only be taken back.
        st.cardMb = -3;
        ui.render(fb, st, now += 100);
        ui.key(Key::Right, now += 100);   // a single choice: the keys stay on it
        ui.key(Key::Ok, now += 100);
        CHECK(host.mounts == 1 && host.formats == 1);
        // A card that cannot be read: it can only be formatted.
        st.cardMb = -2;
        ui.render(fb, st, now += 100);
        ui.key(Key::Ok, now += 100);
        ui.key(Key::Ok, now += 100);
        CHECK(host.formats == 2 && host.ejects == 1);
        // A file the phone is copying: a line on this screen, and one on the map.
        st.cardMb = 3780;
        st.cardIncomingPct = 45;
        ui.render(fb, st, now += 100);
        // No card seen: it can be looked for again, as one may have been put
        // in since; a note says so. A long press goes back to the menu.
        st.cardMb = -1;
        st.cardIncomingPct = -1;
        ui.render(fb, st, now += 2000);  // past the format's note
        ui.key(Key::Ok, now += 100);
        CHECK(host.mounts == 2 && ui.screen() == Ui::Screen::Card);
        CHECK(std::strcmp(ui.toastText(), tr(Str::CardLooking)) == 0);
        ui.key(Key::OkLong, now += 100);
        CHECK(ui.screen() == Ui::Screen::Menu);
        st.cardMb = 3780;
    }
    ui.key(Key::Right, now += 100);  // power off (no firmware waiting: no "update" row)
    ui.key(Key::Ok, now += 100);
    CHECK(host.powerOffs == 1 && ui.screen() == Ui::Screen::Map);
    CHECK(!ui.doorOpen());
    {
        // The line under the bar while a file comes from the phone: a share of it in amber.
        st.cardIncomingPct = 50;
        ui.render(fb, st, now += 100);
        CHECK(fb.data()[theme::kBarH * kScreenW] == theme::kAmber && fb.data()[theme::kBarH * kScreenW + kScreenW - 1] != theme::kAmber);
        st.cardIncomingPct = -1;
        ui.render(fb, st, now += 100);
        CHECK(fb.data()[theme::kBarH * kScreenW] != theme::kAmber);
    }

    // Frame pacing: an empty sky is drawn once a second, a fast aircraft in a
    // close view as often as it takes to see it glide.
    {
        const uint8_t zoomWas = s.zoom;
        s.zoom = 5;
        ui.invalidate();
        t.beginSnapshot();
        t.endSnapshot();
        ui.render(fb, st, now += 7000);  // past any toast
        CHECK(ui.framePeriodMs() == 1000);
        Aircraft jet = plane(0xF1, ui.center().lat + 0.01, ui.center().lon, 450, 90);
        t.beginSnapshot();
        t.add(jet, 0);
        t.endSnapshot();
        s.alertOverhead = false;  // no toast: it would set the pace itself
        ui.render(fb, st, now += 100);
        CHECK(ui.framePeriodMs() >= 200 && ui.framePeriodMs() < 500);
        jet.gsKt = 60;  // a slow one: half a pixel takes longer
        t.beginSnapshot();
        t.add(jet, 0);
        t.endSnapshot();
        ui.render(fb, st, now += 100);
        CHECK(ui.framePeriodMs() == 1000);
        s.alertOverhead = true;
        s.zoom = zoomWas;
        ui.invalidate();
        t.beginSnapshot();
        t.endSnapshot();
        ui.render(fb, st, now += 100);
    }

    // Alerts: an aircraft passing close is announced once, an emergency anywhere
    // in the picture too, and it wakes the display.
    {
        const int overheadsBefore = host.overheads;
        Aircraft close;
        close.hex = 0xC1;
        std::strcpy(close.callsign, "CLOSE1");
        close.pos = {ui.center().lat + 0.02, ui.center().lon};  // about 2 km north
        close.altFt = 9000;
        t.beginSnapshot();
        t.add(close, 0);
        t.endSnapshot();
        ui.render(fb, st, now += 100);
        CHECK(host.overheads == overheadsBefore + 1);
        t.beginSnapshot();
        t.add(close, 0);
        t.endSnapshot();
        ui.render(fb, st, now += 100);
        CHECK(host.overheads == overheadsBefore + 1);  // the same aircraft: not again
        close.onGround = true;                          // parked next door: not worth a sound
        close.hex = 0xC2;
        t.beginSnapshot();
        t.add(close, 0);
        t.endSnapshot();
        ui.render(fb, st, now += 100);
        CHECK(host.overheads == overheadsBefore + 1);

        Aircraft mayday;
        mayday.hex = 0xE1;
        std::strcpy(mayday.callsign, "MAYDAY1");
        mayday.pos = {ui.center().lat + 1.0, ui.center().lon};  // far, but in the data
        mayday.emergency = 3;
        s.screenTimeoutSec = 10;
        ui.render(fb, st, now += 20000);
        CHECK(!ui.displayOn());
        t.beginSnapshot();
        t.add(mayday, 0);
        t.endSnapshot();
        ui.render(fb, st, now += 100);
        CHECK(host.emergencies == 1 && ui.displayOn());
        CHECK(std::strstr(ui.toastText(), "MAYDAY1") && std::strstr(ui.toastText(), tr(Str::Emergency)));
        s.alertEmergency = false;
        mayday.hex = 0xE2;
        t.beginSnapshot();
        t.add(mayday, 0);
        t.endSnapshot();
        ui.render(fb, st, now += 100);
        CHECK(host.emergencies == 1);  // switched off
        s.alertEmergency = true;
        s.screenTimeoutSec = 0;
        t.beginSnapshot();
        t.endSnapshot();
        ui.key(Key::Left, now += 100);  // whatever state the keys left: back to a known one below
        ui.render(fb, st, now += 7000);
    }

    // A firmware waiting on the card adds a row; choosing it starts the installation.
    st.updateVersion = "0.2.0";
    ui.render(fb, st, now);
    ui.key(Key::OkLong, now += 100);
    ui.key(Key::Left, now += 100);   // from the first row back to the last: power off
    ui.key(Key::Left, now += 100);   // the row above it: update
    ui.render(fb, st, now);
    ui.key(Key::Ok, now += 100);
    CHECK(host.updates == 1 && host.powerOffs == 1);
    st.updateVersion = "";
    // While it is being installed the keys do nothing and the screen says so.
    st.updatePercent = 40;
    ui.render(fb, st, now);
    const uint8_t zoomWhileUpdating = s.zoom;
    ui.key(Key::Left, now += 100);
    ui.key(Key::OkLong, now += 100);
    CHECK(s.zoom == zoomWhileUpdating && ui.screen() == Ui::Screen::Map);
    st.updatePercent = -1;
    ui.render(fb, st, now);

    // Screen timeout: the display sleeps, the first key only wakes it.
    s.screenTimeoutSec = 10;
    ui.render(fb, st, now += 5000);
    CHECK(ui.displayOn());
    ui.render(fb, st, now += 6000);
    CHECK(!ui.displayOn() && host.backlight == 0);
    const uint8_t zoomBefore = s.zoom;
    ui.key(Key::Right, now += 100);
    CHECK(ui.displayOn() && s.zoom == zoomBefore && host.backlight == s.brightness);
    // Pairing wakes the display by itself.
    ui.render(fb, st, now += 20000);
    CHECK(!ui.displayOn());
    st.passkey = 123456;
    ui.render(fb, st, now += 100);
    CHECK(ui.displayOn());
    st.passkey = 0;

    // The light is lowered after a while without keys; a key brings it back and still does its job.
    s.screenTimeoutSec = 0;
    s.dimAfterSec = 15;
    s.brightness = 100;
    s.zoom = 2;
    ui.key(Key::OkLong, now += 100);  // into the menu and out again: a known place, and the keys counted from here
    ui.key(Key::OkLong, now += 100);
    CHECK(ui.screen() == Ui::Screen::Map);
    ui.render(fb, st, now += 1000);
    CHECK(ui.backlightNow() == 100);  // (the platform applies a brightness changed from outside)
    ui.render(fb, st, now += 15000);
    CHECK(host.backlight == 50 && ui.backlightNow() == 50 && ui.displayOn());
    ui.key(Key::Right, now += 100);
    CHECK(host.backlight == 100 && s.zoom != 2);
    s.dimAfterSec = 0;                // never
    ui.render(fb, st, now += 60000);
    CHECK(host.backlight == 100);
    s.dimAfterSec = 15;               // a low brightness is not lowered to nothing
    s.brightness = 6;
    ui.render(fb, st, now += 100);
    CHECK(host.backlight == 5);
    st.passkey = 123456;              // a code to read: full light
    ui.render(fb, st, now += 100);
    CHECK(host.backlight == 6);
    st.passkey = 0;
    s.brightness = 100;
    s.screenTimeoutSec = 30;          // sleeping wins over the lowered light, and waking gives it all back
    ui.render(fb, st, now += 20000);
    CHECK(host.backlight == 50 && ui.displayOn());
    ui.render(fb, st, now += 15000);
    CHECK(host.backlight == 0 && !ui.displayOn() && ui.backlightNow() == 0);
    ui.key(Key::Ok, now += 100);
    CHECK(host.backlight == 100 && ui.displayOn());
    s.screenTimeoutSec = 0;
    {
        // Left on with nobody at the keys, the device switches itself off:
        // once, after the time chosen. A key starts the wait again, and a
        // file coming to the card holds it back until it has arrived.
        s.offAfterSec = 300;
        const int offs = host.powerOffs;
        ui.key(Key::OkLong, now += 100);  // into the menu and out: the last key
        ui.key(Key::OkLong, now += 100);
        ui.render(fb, st, now += 299000);
        CHECK(host.powerOffs == offs);
        const int lightBefore = host.backlight;  // lowered by now, and left so: no flash before the dark
        ui.render(fb, st, now += 2000);
        CHECK(host.powerOffs == offs + 1 && host.backlight == lightBefore && lightBefore < s.brightness);
        ui.render(fb, st, now += 1000);
        CHECK(host.powerOffs == offs + 1);
        ui.key(Key::OkLong, now += 100);
        ui.key(Key::OkLong, now += 100);
        st.cardIncomingPct = 50;
        ui.render(fb, st, now += 400000);
        CHECK(host.powerOffs == offs + 1);
        st.cardIncomingPct = -1;
        ui.render(fb, st, now += 100);
        CHECK(host.powerOffs == offs + 2);
        s.offAfterSec = 0;  // never
        ui.render(fb, st, now += 4000000);
        CHECK(host.powerOffs == offs + 2);
        ui.key(Key::OkLong, now += 100);
        ui.key(Key::OkLong, now += 100);
    }
    {
        // An emergency is worth the full light.
        ui.render(fb, st, now += 20000);
        CHECK(host.backlight == 50);
        Aircraft mayday;
        mayday.hex = 0xE3;
        std::strcpy(mayday.callsign, "MAYDAY3");
        mayday.pos = {ui.center().lat + 1.0, ui.center().lon};
        mayday.emergency = 3;
        t.beginSnapshot();
        t.add(mayday, 0);
        t.endSnapshot();
        ui.render(fb, st, now += 100);
        CHECK(host.backlight == 100);
    }

    // Every screen draws with an empty world too (no map, no aircraft, no link).
    t.clear();
    Status empty;
    ui.render(fb, empty, now += 100);
    empty.wifiConnecting = true;
    ui.render(fb, empty, now += 100);
    CHECK(ui.queryRadiusKm() > 0);
}

// ------------------------------------------------------- aircraft tables ------

struct TypeRow {
    const char* designator;
    const char* what;  // kind, engines, engine kind, weight: '-' for "not known"
    const char* name;
};
struct OperatorRow {
    const char* prefix;
    const char* name;
};

// Tables as tools/aircraft writes them. The rows are given sorted, as the tool leaves them.
static std::vector<uint8_t> aircraftTables(const std::vector<TypeRow>& types, const std::vector<OperatorRow>& operators) {
    std::vector<uint8_t> text(1, 0);
    auto name = [&](const char* s) {
        const uint32_t at = uint32_t(text.size());
        text.insert(text.end(), s, s + std::strlen(s) + 1);
        return at;
    };
    std::vector<uint8_t> m(36, 0);
    for (const TypeRow& t : types) {
        uint8_t r[12] = {};
        std::memcpy(r, t.designator, std::strlen(t.designator));
        for (int i = 0; i < 4; ++i) r[4 + i] = t.what[i] == '-' ? 0 : uint8_t(t.what[i]);
        put32(r + 8, name(t.name));
        m.insert(m.end(), r, r + sizeof r);
    }
    for (const OperatorRow& o : operators) {
        uint8_t r[8] = {};
        std::memcpy(r, o.prefix, 3);
        put32(r + 4, name(o.name));
        m.insert(m.end(), r, r + sizeof r);
    }
    std::memcpy(m.data(), "PRAC", 4);
    put16(&m[4], kAircraftFormatVersion);
    put32(&m[8], uint32_t(types.size()));
    put32(&m[12], 36);
    put32(&m[16], uint32_t(operators.size()));
    put32(&m[20], uint32_t(36 + 12 * types.size()));
    put32(&m[24], uint32_t(m.size()));
    put32(&m[28], uint32_t(text.size()));
    put32(&m[32], 534);
    m.insert(m.end(), text.begin(), text.end());
    return m;
}

static const std::vector<TypeRow> kTestTypes = {
    {"A1", "L1PM", "DOUGLAS A-1 Skyraider"},
    {"A21N", "L2JM", "AIRBUS A-321neo"},
    {"A388", "L4JJ", "AIRBUS A-380-800"},
    {"B789", "L2JH", "BOEING 787-9 Dreamliner"},
    {"C172", "L1PL", "CESSNA 172 Skyhawk"},
    {"EC35", "H2TL", "AIRBUS HELICOPTERS EC-135/635"},
    {"GLID", "L0-L", "Glider"},
    {"P180", "L2TL", "PIAGGIO P-180 Avanti"},
    {"V22", "T2TM", "BELL-BOEING V-22 Osprey"},
    {"ZZZZ", "----", ""},
};
static const std::vector<OperatorRow> kTestOperators = {
    {"DLH", "Deutsche Lufthansa AG Koeln"},
    {"ETH", "Ethiopian Airlines Corporation"},
    {"ITY", "Italia Trasporto Aereo"},
    {"RYR", "Ryanair"},
};

// The tables that name a type and an airline: what is found, what is not, and
// a file that is not what it says.
static void testAircraftInfo() {
    const std::vector<uint8_t> bytes = aircraftTables(kTestTypes, kTestOperators);
    AircraftInfo info;
    CHECK(!info.ok());
    AircraftInfo::Type type;
    CHECK(!info.type("A21N", type) && info.airline("ITY894") == nullptr);  // nothing open: nothing known
    CHECK(info.open(bytes.data(), bytes.size()) && info.ok());

    CHECK(info.type("A21N", type));
    CHECK(std::strcmp(type.name, "AIRBUS A-321neo") == 0);
    CHECK(type.kind == 'L' && type.engines == '2' && type.engineKind == 'J' && type.weight == 'M');
    CHECK(info.type("A1", type) && std::strcmp(type.name, "DOUGLAS A-1 Skyraider") == 0);  // the first, and a short one
    CHECK(info.type("ZZZZ", type) && type.name[0] == 0 && type.kind == 0 && type.weight == 0);  // the last
    CHECK(info.type("GLID", type) && type.engines == '0' && type.engineKind == 0);
    CHECK(!info.type("A21", type) && type.name[0] == 0);   // the start of a designator is not the designator
    CHECK(!info.type("A21NX", type) && !info.type("", type) && !info.type(nullptr, type) && !info.type("B738", type));

    CHECK(std::strcmp(info.airline("ITY894"), "Italia Trasporto Aereo") == 0);
    CHECK(std::strcmp(info.airline("DLH2CT"), "Deutsche Lufthansa AG Koeln") == 0);
    CHECK(std::strcmp(info.airline("RYR8TB"), "Ryanair") == 0);
    CHECK(info.airline("AZA123") == nullptr);  // not in the table
    CHECK(info.airline("ITYAB") == nullptr);   // letters where a flight has its number: a registration
    CHECK(info.airline("ITY") == nullptr && info.airline("IT") == nullptr && info.airline("") == nullptr);
    CHECK(info.airline("ity894") == nullptr && info.airline("9HWDE") == nullptr && info.airline(nullptr) == nullptr);

    info.close();
    CHECK(!info.ok() && !info.type("A21N", type));

    // A file that is something else, of another version, cut short, or with
    // tables that say they are longer than the file: not opened at all.
    {
        std::vector<uint8_t> bad = bytes;
        bad[0] = 'X';
        CHECK(!info.open(bad.data(), bad.size()));
        bad = bytes;
        put16(&bad[4], uint16_t(kAircraftFormatVersion + 1));
        CHECK(!info.open(bad.data(), bad.size()));
        CHECK(!info.open(bytes.data(), 35) && !info.open(bytes.data(), 0) && !info.open(nullptr, 100));
        CHECK(!info.open(bytes.data(), bytes.size() - 1));  // the names lose their end
        bad = bytes;
        put32(&bad[8], 0x20000000);  // types: more than the file holds, and than 32 bits hold when multiplied
        CHECK(!info.open(bad.data(), bad.size()));
        bad = bytes;
        put32(&bad[20], uint32_t(bad.size() + 1));  // the operators start past the end
        CHECK(!info.open(bad.data(), bad.size()));
        bad = bytes;
        bad.back() = 'x';  // the last name does not end
        CHECK(!info.open(bad.data(), bad.size()));
        bad = bytes;
        put32(&bad[28], 0);  // no names at all
        CHECK(!info.open(bad.data(), bad.size()));
        CHECK(!info.ok());
    }
    // A name that points past the names is no name, not a read outside the file.
    {
        std::vector<uint8_t> odd = bytes;
        put32(&odd[36 + 12 + 8], 0x7fffffff);  // the second type, A21N
        CHECK(info.open(odd.data(), odd.size()));
        CHECK(info.type("A21N", type) && type.name[0] == 0 && type.weight == 'M');
    }
    // Empty tables are tables: nothing is found in them.
    {
        const std::vector<uint8_t> none = aircraftTables({}, {});
        CHECK(info.open(none.data(), none.size()));
        CHECK(!info.type("A21N", type) && info.airline("ITY894") == nullptr);
    }
}

// The page about the aircraft itself, after the page of its flight: there only
// when the tables are, and showing only what they say.
static void testAircraftPage() {
    Settings s;
    s.setDefaults();
    s.zoom = 2;
    Traffic t;
    RouteCache routes;
    RecordingHost host;
    Ui ui(s, t, routes, nullptr, host);
    std::vector<Color> px(kScreenW * kScreenH, 0);
    Canvas fb(px.data(), kScreenW, kScreenH);
    Status st;
    st.link = LinkKind::Wifi;
    st.hasData = true;
    uint32_t now = 1000;
    std::vector<TextBox> texts;
    fb.traceText(&texts);
    auto shows = [&](const char* what) {  // a frame now: is that text in it?
        texts.clear();
        ui.render(fb, st, now += 100);
        for (const TextBox& b : texts) {
            if (b.text == what) return true;
        }
        return false;
    };
    auto has = [&](const char* what) {  // ... and in the frame just drawn?
        for (const TextBox& b : texts) {
            if (b.text == what) return true;
        }
        return false;
    };
    auto lineOf = [&](const char* what) {  // where a text of the frame just drawn is, or -1
        for (const TextBox& b : texts) {
            if (b.text == what) return b.y1;
        }
        return -1;
    };

    const LatLon home = s.places[0].pos;
    auto fly = [&](const std::vector<Aircraft>& all) {
        t.beginSnapshot();
        for (const Aircraft& a : all) t.add(a, 0);
        t.endSnapshot();
    };
    auto craft = [&](uint32_t hex, double north, const char* callsign, const char* type, const char* reg) {
        Aircraft a = plane(hex, home.lat + north, home.lon, 400, 90);
        std::strcpy(a.callsign, callsign);
        std::strcpy(a.type, type);
        std::strcpy(a.reg, reg);
        return a;
    };
    const Aircraft airliner = craft(0x4CAE18, 0.05, "ITY894", "A21N", "EI-HXB");
    const Aircraft dreamliner = craft(0x040142, 0.10, "ETH739", "B789", "ET-AUQ");
    const Aircraft helicopter = craft(0x33FF01, 0.15, "IDRAR", "EC35", "I-DRAR");
    const Aircraft glider = craft(0x01000000 | 0x4B1234, 0.20, "", "GLID", "");
    const Aircraft unknown = craft(0x3C65D2, 0.25, "DLH2CT", "B738", "D-AINR");  // a type the tables lack
    const Aircraft nameless = craft(0x4D2245, 0.30, "", "", "");
    fly({airliner, dreamliner, helicopter, glider, unknown, nameless});

    // Without the tables the flight's page is the only one: there are no pages to turn.
    CHECK(!shows("nothing"));
    ui.key(Key::Ok, now += 100);
    CHECK(ui.selected() == 0x4CAE18);
    ui.key(Key::Ok, now += 100);
    CHECK(ui.screen() == Ui::Screen::Detail);
    CHECK(shows("MAP") && !has("PAGE"));
    ui.key(Key::Right, now += 100);
    CHECK(ui.screen() == Ui::Screen::Detail && ui.selected() == 0x4CAE18);
    ui.key(Key::Ok, now += 100);
    CHECK(ui.screen() == Ui::Screen::Map && ui.selected() == 0x4CAE18);

    // Tables that could not be opened are no tables.
    AircraftInfo info;
    ui.setAircraftInfo(&info);
    ui.key(Key::Ok, now += 100);
    CHECK(ui.screen() == Ui::Screen::Detail && shows("MAP") && !has("PAGE"));
    ui.key(Key::Ok, now += 100);
    CHECK(ui.screen() == Ui::Screen::Map);

    // With them the side keys turn to the aircraft's page and back, round and round.
    const std::vector<uint8_t> bytes = aircraftTables(kTestTypes, kTestOperators);
    CHECK(info.open(bytes.data(), bytes.size()));
    ui.key(Key::Ok, now += 100);
    CHECK(shows("PAGE") && has("MAP"));
    ui.key(Key::Right, now += 100);
    CHECK(ui.screen() == Ui::Screen::Aircraft && ui.selected() == 0x4CAE18);
    CHECK(shows("AIRBUS A-321neo") && has("Italia Trasporto Aereo") && has("ITY894") && has("A21N"));
    CHECK(has("EI-HXB") && has("2 JET") && has("MEDIUM") && has("4CAE18") && has("PAGE") && has("MAP"));
    CHECK(!has("KIND") && !has("TYPE NOT KNOWN"));  // an ordinary aeroplane is not called one
    const int oneLineRows = lineOf("REGISTRATION");
    ui.key(Key::Right, now += 100);
    CHECK(ui.screen() == Ui::Screen::Detail && ui.selected() == 0x4CAE18);
    ui.key(Key::Left, now += 100);
    CHECK(ui.screen() == Ui::Screen::Aircraft && ui.selected() == 0x4CAE18);
    ui.key(Key::Left, now += 100);
    CHECK(ui.screen() == Ui::Screen::Detail);
    ui.key(Key::Right, now += 100);
    ui.key(Key::Ok, now += 100);
    CHECK(ui.screen() == Ui::Screen::Map && ui.selected() == 0x4CAE18);  // still chosen: it is in the picture

    // Another aircraft is chosen on the map; its pages open on its flight.
    auto open = [&](uint32_t hex) {
        if (ui.screen() != Ui::Screen::Map) ui.key(Key::Ok, now += 100);
        for (int i = 0; i < 10 && ui.selected() != hex; ++i) ui.key(Key::Right, now += 100);
        ui.key(Key::Ok, now += 100);
        CHECK(ui.screen() == Ui::Screen::Detail && ui.selected() == hex);
        ui.key(Key::Right, now += 100);
        CHECK(ui.screen() == Ui::Screen::Aircraft && ui.selected() == hex);
    };
    open(0x040142);
    // Names too long for a line take two, and the rows move down by as much.
    CHECK(shows("BOEING 787-9") && has("Dreamliner") && has("Ethiopian Airlines") && has("Corporation"));
    CHECK(has("HEAVY") && has("040142"));
    CHECK(lineOf("REGISTRATION") == oneLineRows + 20);

    open(0x33FF01);
    // A helicopter is called one, and its engines are turbines; a registration as callsign names no airline.
    CHECK(shows("HELICOPTER") && has("KIND") && has("2 TURBINE") && has("LIGHT") && has("I-DRAR"));
    CHECK(has("AIRBUS HELICOPTERS") && has("EC-135/635"));
    for (const TextBox& b : texts) CHECK(b.y1 < kScreenH - 13 || b.text == "PAGE" || b.text == "MAP");  // five rows and a second line: all above the keys' line

    open(0x01000000 | 0x4B1234);
    // A glider has no engines; an address the network made up is marked; no registration is "--".
    CHECK(shows("Glider") && has("NONE") && has("~4B1234") && has("--") && has("LIGHT"));

    open(0x3C65D2);
    // A type the tables lack: said so, with the airline, the registration and the address.
    CHECK(shows("TYPE NOT KNOWN") && has("Deutsche Lufthansa") && has("AG Koeln") && has("D-AINR") && has("3C65D2"));
    CHECK(!has("ENGINES") && !has("WEIGHT") && !has("KIND"));

    open(0x4D2245);
    CHECK(shows("TYPE NOT KNOWN") && has("4D2245") && !has("ENGINES"));

    // OK held: the map, with nothing chosen.
    ui.key(Key::OkLong, now += 100);
    CHECK(ui.screen() == Ui::Screen::Map && ui.selected() == 0);

    // The aircraft goes away while its page is open: back to the map.
    ui.key(Key::Ok, now += 100);
    ui.key(Key::Ok, now += 100);
    ui.key(Key::Right, now += 100);
    CHECK(ui.screen() == Ui::Screen::Aircraft && ui.selected() == 0x4CAE18);
    fly({dreamliner});
    ui.render(fb, st, now += 100);
    CHECK(ui.screen() == Ui::Screen::Map && ui.selected() == 0);

    // The card goes away while the page is open: the page stays, with what the
    // transponder says, and is no longer one of several.
    fly({airliner});
    ui.key(Key::Ok, now += 100);
    ui.key(Key::Ok, now += 100);
    ui.key(Key::Right, now += 100);
    CHECK(ui.screen() == Ui::Screen::Aircraft && shows("AIRBUS A-321neo"));
    info.close();
    CHECK(shows("TYPE NOT KNOWN") && has("EI-HXB") && has("4CAE18") && !has("AIRBUS A-321neo") && !has("PAGE"));
    ui.setAircraftInfo(nullptr);
    CHECK(shows("TYPE NOT KNOWN"));
    ui.key(Key::Left, now += 100);  // the only page left is the flight's
    CHECK(ui.screen() == Ui::Screen::Detail && ui.selected() == 0x4CAE18);
    ui.key(Key::Ok, now += 100);
    CHECK(ui.screen() == Ui::Screen::Map);
}

// How far along a route, and in how long at the airport: an estimate from the
// speed the aircraft has, or the one its kind cruises at while it climbs out.
static void testRouteProgress() {
    Route r;
    r.state = Route::State::Known;
    r.hasAirports = true;
    r.fromPos = {41.80, 12.25};  // Rome
    r.toPos = {49.01, 2.55};     // Paris
    const double whole = distanceKm(r.fromPos, r.toPos);
    auto at = [&](double toGoKm, int32_t altFt, float gsKt) {  // between the two, flying to the airport
        Aircraft a = plane(1, 0, 0, gsKt, 0);
        double near = 0, far = 1;  // how much of the way back to the first airport
        for (int i = 0; i < 40; ++i) {
            const double f = (near + far) / 2;
            a.pos = {r.toPos.lat + (r.fromPos.lat - r.toPos.lat) * f, r.toPos.lon + (r.fromPos.lon - r.toPos.lon) * f};
            (distanceKm(a.pos, r.toPos) < toGoKm ? near : far) = f;
        }
        a.trackDeg = float(bearingDeg(a.pos, r.toPos));
        a.altFt = altFt;
        return a;
    };

    // Cruising: at its speed, a tenth and five minutes more, to the nearest five.
    RouteProgress p = routeProgress(at(500, 36000, 450), r, 0);
    CHECK_NEAR(p.toGoKm, 500, 0.01);
    CHECK_NEAR(p.flownKm, whole - 500, 3);
    CHECK(p.minutesLeft == 45);  // 36 minutes of flight
    CHECK(routeProgress(at(500, 36000, 450), r, 'J').minutesLeft == 45);  // its kind changes nothing there

    // Climbing out: its speed says little; the one its kind cruises at, if known.
    CHECK(routeProgress(at(1000, 5000, 186), r, 'J').minutesLeft == 85);
    CHECK(routeProgress(at(1000, 5000, 186), r, 'T').minutesLeft == 135);
    CHECK(routeProgress(at(1000, 5000, 186), r, 0).minutesLeft == -1);
    CHECK(routeProgress(at(1000, 5000, 186), r, 'P').minutesLeft == -1);
    CHECK(routeProgress(at(1000, 15000, 480), r, 'J').minutesLeft == 80);  // already faster than that
    CHECK(routeProgress(at(1000, 19999, 300), r, 0).minutesLeft == -1);
    CHECK(routeProgress(at(1000, 20000, 300), r, 0).minutesLeft == 125);

    // Near the end the speed it has is the one that counts, low as it flies;
    // short times are not rounded.
    CHECK(routeProgress(at(150, 9000, 250), r, 0).minutesLeft == 25);
    CHECK(routeProgress(at(40, 3000, 180), r, 0).minutesLeft == 13);
    CHECK(routeProgress(at(40, 3000, 99), r, 'J').minutesLeft == -1);  // too slow to be on its way

    // No estimate on the ground, without a track, or flying away from there:
    // but close by an aircraft may turn its back to line up.
    Aircraft a = at(500, 36000, 450);
    a.onGround = true;
    p = routeProgress(a, r, 'J');
    CHECK(p.minutesLeft == -1);
    CHECK_NEAR(p.toGoKm, 500, 0.01);  // the distances are there all the same
    a = at(500, 36000, 450);
    a.hasTrack = false;
    CHECK(routeProgress(a, r, 'J').minutesLeft == -1);
    a = at(500, 36000, 450);
    a.trackDeg = float(std::fmod(a.trackDeg + 180.0, 360.0));
    CHECK(routeProgress(a, r, 'J').minutesLeft == -1);
    a.trackDeg = float(std::fmod(a.trackDeg + 95.0, 360.0));  // 85 degrees off: still on its way
    CHECK(routeProgress(a, r, 'J').minutesLeft == 45);
    a = at(40, 3000, 180);
    a.trackDeg = float(std::fmod(a.trackDeg + 180.0, 360.0));
    CHECK(routeProgress(a, r, 0).minutesLeft == 13);
}

// The page about the route, between the flight's and the aircraft's: there
// only for a route whose two airports are known.
static void testRoutePage() {
    Settings s;
    s.setDefaults();
    s.zoom = 2;
    Traffic t;
    RouteCache routes;
    RecordingHost host;
    Ui ui(s, t, routes, nullptr, host);
    std::vector<Color> px(kScreenW * kScreenH, 0);
    Canvas fb(px.data(), kScreenW, kScreenH);
    Status st;
    st.link = LinkKind::Wifi;
    st.hasData = true;
    st.timeValid = true;
    st.hour = 22;
    st.minute = 30;
    uint32_t now = 1000;
    std::vector<TextBox> texts;
    fb.traceText(&texts);
    auto shows = [&](const char* what) {  // a frame now: is that text in it?
        texts.clear();
        ui.render(fb, st, now += 100);
        for (const TextBox& b : texts) {
            if (b.text == what) return true;
        }
        return false;
    };
    auto has = [&](const char* what) {  // ... and in the frame just drawn?
        for (const TextBox& b : texts) {
            if (b.text == what) return true;
        }
        return false;
    };

    const LatLon home = s.places[0].pos;
    Aircraft a = plane(0x4CAE18, home.lat, home.lon, 400, 0);  // northbound, cruising
    std::strcpy(a.callsign, "ITY894");
    std::strcpy(a.type, "A21N");
    auto fly = [&] {
        t.beginSnapshot();
        t.add(a, 0);
        t.endSnapshot();
    };
    fly();
    Route r;
    std::strcpy(r.callsign, "ITY894");
    std::strcpy(r.from, "FCO");
    std::strcpy(r.to, "ATH");
    std::strcpy(r.fromName, "Rome");
    std::strcpy(r.toName, "Athens");
    r.state = Route::State::Known;

    ui.render(fb, st, now += 100);
    ui.key(Key::Ok, now += 100);
    ui.key(Key::Ok, now += 100);
    CHECK(ui.screen() == Ui::Screen::Detail);

    // A route with no airports' places has no page: the codes are on the flight's.
    routes.put(r);
    CHECK(shows("FCO") && has("ATH") && !has("PAGE"));
    ui.key(Key::Right, now += 100);
    CHECK(ui.screen() == Ui::Screen::Detail);

    // With them: the way done and left, the time left and the landing by the device's clock.
    r.hasAirports = true;
    r.fromPos = advance(home, 180, 300);
    r.toPos = advance(home, 0, 500);
    routes.put(r);
    CHECK(shows("PAGE") && has("MAP"));
    const int mark = 20 + Canvas::textWidth("PAGE") + 4, markY = kScreenH - 9;
    const Color here = px[markY * kScreenW + mark];
    CHECK(here != px[markY * kScreenW + mark + 6]);  // the first of two pages is the one shown
    ui.key(Key::Right, now += 100);
    CHECK(ui.screen() == Ui::Screen::Route && ui.selected() == 0x4CAE18);
    CHECK(shows("FLOWN") && has("TO GO") && has("TIME LEFT") && has("ARRIVAL"));
    CHECK(has("ITY894") && has("FCO") && has("ATH") && has("Rome") && has("Athens") && has("PAGE") && has("MAP"));
    CHECK(has("300 KM") && has("500 KM") && has("~50 MIN") && has("~23:20"));
    CHECK(px[markY * kScreenW + mark + 6] == here && px[markY * kScreenW + mark] != here);  // now the second
    // The bar is filled as far as the aircraft has come: three eighths of the way.
    const int barFrom = 6, barTo = kScreenW - 7, barAt = barFrom + int(std::lround(0.375 * (barTo - barFrom)));
    CHECK(px[78 * kScreenW + barAt - 3] != px[78 * kScreenW + barAt + 3]);
    CHECK(px[78 * kScreenW + barFrom] == px[78 * kScreenW + barAt - 3]);
    CHECK(px[78 * kScreenW + barTo] == px[78 * kScreenW + barAt + 3]);

    s.units = Units::Nautical;
    CHECK(shows("162 NM") && has("270 NM"));
    s.units = Units::Aviation;
    st.hour = 23;
    st.minute = 40;
    CHECK(shows("~00:30"));  // past midnight
    st.timeValid = false;
    CHECK(shows("~50 MIN") && !has("~00:30") && has("--"));  // no clock, no hour of landing
    st.timeValid = true;

    // A long way: hours and minutes.
    r.toPos = advance(home, 0, 1500);
    routes.put(r);
    CHECK(shows("1500 KM") && has("~2 H 20") && has("~02:00"));
    r.toPos = advance(home, 0, 500);
    routes.put(r);

    // Climbing out, its speed says nothing of the time: none without the card's
    // tables, the one of its kind with them. The aircraft's page comes third.
    a.altFt = 5000;
    a.gsKt = 186;
    fly();
    CHECK(shows("500 KM") && has("--") && !has("~50 MIN"));
    AircraftInfo info;
    const std::vector<uint8_t> bytes = aircraftTables(kTestTypes, kTestOperators);
    CHECK(info.open(bytes.data(), bytes.size()));
    ui.setAircraftInfo(&info);
    CHECK(shows("~45 MIN") && has("~00:25"));
    ui.key(Key::Right, now += 100);
    CHECK(ui.screen() == Ui::Screen::Aircraft && shows("AIRBUS A-321neo"));
    ui.key(Key::Right, now += 100);
    CHECK(ui.screen() == Ui::Screen::Detail);
    ui.key(Key::Left, now += 100);
    CHECK(ui.screen() == Ui::Screen::Aircraft);
    ui.key(Key::Left, now += 100);
    CHECK(ui.screen() == Ui::Screen::Route && ui.selected() == 0x4CAE18);

    // On the ground: where it is on the way, and no times.
    a.onGround = true;
    fly();
    s.filter = Filter::All;
    CHECK(shows("FLOWN") && has("--") && !has("~45 MIN"));
    a.onGround = false;
    fly();

    // In Italian.
    s.language = Language::Italian;
    CHECK(shows("PERCORSI") && has("MANCANO") && has("TEMPO") && has("ARRIVO") && has("PAGINA") && has("MAPPA"));
    CHECK(has("ROMA") && has("ATENE"));
    s.language = Language::English;
    CHECK(shows("FLOWN"));

    // OK: the map, with the aircraft still chosen.
    ui.key(Key::Ok, now += 100);
    CHECK(ui.screen() == Ui::Screen::Map && ui.selected() == 0x4CAE18);
    ui.key(Key::Ok, now += 100);
    ui.key(Key::Right, now += 100);
    CHECK(ui.screen() == Ui::Screen::Route);

    // The route turns out not to be known while its page is open: the flight's page.
    r.state = Route::State::NotFound;
    routes.put(r);
    CHECK(shows("ROUTE UNKNOWN") && ui.screen() == Ui::Screen::Detail);
    // One the aircraft cannot be flying has no page either.
    r.state = Route::State::Known;
    r.fromPos = advance(home, 90, 3000);
    r.toPos = advance(home, 90, 4000);
    routes.put(r);
    ui.key(Key::Right, now += 100);
    CHECK(ui.screen() == Ui::Screen::Aircraft && !shows("FLOWN"));
    r.fromPos = advance(home, 180, 300);
    r.toPos = advance(home, 0, 500);
    routes.put(r);
    ui.key(Key::Left, now += 100);
    CHECK(ui.screen() == Ui::Screen::Route);

    // The aircraft goes away while the page is open: back to the map.
    t.beginSnapshot();
    t.endSnapshot();
    ui.render(fb, st, now += 100);
    CHECK(ui.screen() == Ui::Screen::Map && ui.selected() == 0);
}

// The detailed map from the releases, asked for on the card's screen: offered
// with Wi-Fi and a card ready, not while a file is coming to the card. How the
// download ended is said once.
static void testCardDownload() {
    Settings s;
    s.setDefaults();
    Traffic t;
    RouteCache routes;
    RecordingHost host;
    Ui ui(s, t, routes, nullptr, host);
    std::vector<Color> px(kScreenW * kScreenH, 0);
    Canvas fb(px.data(), kScreenW, kScreenH);
    Status st;
    st.link = LinkKind::Wifi;
    st.hasData = true;
    st.cardMb = 3780;
    uint32_t now = 1000;
    std::vector<TextBox> texts;
    fb.traceText(&texts);
    auto shows = [&](const char* what) {  // a frame now: is that text in it?
        texts.clear();
        ui.render(fb, st, now += 100);
        for (const TextBox& b : texts) {
            if (b.text == what) return true;
        }
        return false;
    };
    auto openCard = [&] {
        ui.key(Key::OkLong, now += 100);  // the menu...
        for (int i = 0; i < 13; ++i) ui.key(Key::Right, now += 100);
        ui.key(Key::Ok, now += 100);      // ...and its card row
        CHECK(ui.screen() == Ui::Screen::Card);
    };
    auto lastRow = [&] {
        ui.key(Key::Left, now += 100);    // round from the first row to the last
        ui.key(Key::Ok, now += 100);
    };
    ui.render(fb, st, now);
    CHECK(host.dataChecks == 0);  // nothing is asked of the network from the map

    // Opening the screen reads the list, once; until it says something there is
    // no row about it and nothing to download: the last row is "format".
    openCard();
    CHECK(!shows(tr(Str::DataLabel)) && host.dataChecks == 1);
    st.dataNews = DataNews::Checking;
    CHECK(shows(tr(Str::DataChecking)) && shows(tr(Str::DataLabel)) && host.dataChecks == 1);
    lastRow();
    CHECK(host.dataGets == 0 && host.formats == 0);
    ui.key(Key::Right, now += 100);   // moving away is a "no"

    // Nothing new: said, and still nothing to download.
    st.dataNews = DataNews::UpToDate;
    CHECK(shows(tr(Str::DataUpToDate)));
    lastRow();
    CHECK(host.dataGets == 0 && host.formats == 0);
    ui.key(Key::Right, now += 100);

    // Something new: how much, and a row to get it.
    st.dataNews = DataNews::New;
    st.dataNewKb = 21748;
    CHECK(shows((std::string(tr(Str::DataNew)) + " 22 MB").c_str()) && shows(tr(Str::CardGetData)));
    st.dataNewKb = 254;  // a small file in kilobytes, counted as the megabytes are
    CHECK(shows((std::string(tr(Str::DataNew)) + " 260 KB").c_str()));
    st.dataNewKb = 976;  // the last of them
    CHECK(shows((std::string(tr(Str::DataNew)) + " 999 KB").c_str()));
    st.dataNewKb = 977;
    CHECK(shows((std::string(tr(Str::DataNew)) + " 1 MB").c_str()));
    st.dataNewKb = 0;  // never "0 KB"
    CHECK(shows((std::string(tr(Str::DataNew)) + " 1 KB").c_str()));
    st.dataNewKb = 21748;
    lastRow();
    CHECK(host.dataGets == 1 && std::strcmp(ui.toastText(), tr(Str::CardGetting)) == 0);

    // While it comes the row gives way: the last one is "format" again (which
    // asks first), and the progress is where the news was.
    st.cardIncomingPct = 0;
    st.cardIncomingFromWifi = true;
    ui.render(fb, st, now += 2000);
    CHECK(shows(tr(Str::FromWifi)) && !shows(tr(Str::DataLabel)) && !shows(tr(Str::CardGetData)));
    lastRow();
    CHECK(host.dataGets == 1 && host.formats == 0);
    ui.key(Key::Right, now += 100);
    // One of several files says which.
    st.dataFileNo = 1;
    st.dataFileCount = 2;
    CHECK(shows((std::string(tr(Str::MapData)) + " 1 " + tr(Str::Of) + " 2").c_str()) && !shows(tr(Str::FromWifi)));
    st.dataFileNo = st.dataFileCount = 1;
    CHECK(shows(tr(Str::FromWifi)));

    // It arrived: a note says so once, and the row says there is nothing new.
    st.cardIncomingPct = -1;
    st.cardIncomingFromWifi = false;
    st.dataFileNo = st.dataFileCount = 0;
    st.dataNews = DataNews::UpToDate;
    st.dataDownloadsEnded = 1;
    st.dataDownloadOk = true;
    ui.render(fb, st, now += 2000);
    CHECK(std::strcmp(ui.toastText(), tr(Str::DataUpdated)) == 0);
    now += 2000;  // the note goes
    CHECK(shows(tr(Str::DataUpToDate)) && ui.toastText()[0] == 0 && !shows(tr(Str::CardGetData)));
    ui.render(fb, st, now += 2000);
    CHECK(ui.toastText()[0] == 0);  // said once
    CHECK(host.dataChecks == 1);    // and the list was not read again meanwhile

    // A newer file appears in the list, and this time the download fails: the
    // note, then the row keeps saying it, with the way to try again.
    st.dataNews = DataNews::New;
    CHECK(shows(tr(Str::CardGetData)));
    lastRow();
    CHECK(host.dataGets == 2 && host.ejects == 0);
    st.dataDownloadsEnded = 2;
    st.dataDownloadOk = false;
    ui.render(fb, st, now += 100);
    CHECK(std::strcmp(ui.toastText(), tr(Str::DownloadFailed)) == 0);
    now += 2000;
    CHECK(shows(tr(Str::DataFailed)) && shows(tr(Str::CardGetData)));

    // Asked again and failed at once, between two frames: the result is the
    // same as before, the count is not, and it is said again.
    lastRow();                        // (after an action the first row is chosen again)
    CHECK(host.dataGets == 3 && host.ejects == 0);
    CHECK(!shows(tr(Str::DataFailed)));  // asking takes the old failure away
    st.dataDownloadsEnded = 3;
    ui.render(fb, st, now += 100);
    CHECK(std::strcmp(ui.toastText(), tr(Str::DownloadFailed)) == 0);
    now += 2000;

    // Leaving the screen ends it, and coming back reads the list again.
    ui.key(Key::OkLong, now += 100);  // the menu, still on its card row
    CHECK(ui.screen() == Ui::Screen::Menu);
    ui.key(Key::Ok, now += 100);
    CHECK(ui.screen() == Ui::Screen::Card && !shows(tr(Str::DataFailed)) && host.dataChecks == 2);

    // The list did not come: said in its row, and the download row is the way to try again.
    st.dataNews = DataNews::NoAnswer;
    CHECK(shows(tr(Str::DataNoAnswer)) && shows(tr(Str::CardGetData)));
    lastRow();
    CHECK(host.dataGets == 4);
    now += 2000;

    // An ending that comes while elsewhere is said there.
    ui.key(Key::OkLong, now += 100);  // the menu
    ui.key(Key::OkLong, now += 100);  // the map
    CHECK(ui.screen() == Ui::Screen::Map);
    st.dataNews = DataNews::UpToDate;
    st.dataDownloadsEnded = 4;
    st.dataDownloadOk = true;
    ui.render(fb, st, now += 100);
    CHECK(std::strcmp(ui.toastText(), tr(Str::DataUpdated)) == 0);
    now += 2000;

    // The card changed (a file from the phone, a format): what the list said no
    // longer holds, and with the screen open it is read again, not at every frame.
    openCard();
    ui.render(fb, st, now += 100);
    CHECK(host.dataChecks == 3);
    st.dataNews = DataNews::Unknown;
    ui.render(fb, st, now += 100);
    ui.render(fb, st, now += 100);
    CHECK(host.dataChecks == 3);
    ui.render(fb, st, now += 5000);
    CHECK(host.dataChecks == 4);
    ui.render(fb, st, now += 100);
    CHECK(host.dataChecks == 4);

    // Without Wi-Fi there is nothing to download with: no row, no reading of
    // the list, and two actions, the last of which is "format".
    st.link = LinkKind::Phone;
    st.dataNews = DataNews::New;      // what was known before Wi-Fi went
    ui.render(fb, st, now += 6000);
    CHECK(!shows(tr(Str::DataLabel)) && !shows(tr(Str::CardGetData)) && host.dataChecks == 4);
    lastRow();
    CHECK(host.dataGets == 4 && host.formats == 0);
    ui.key(Key::Ok, now += 100);      // the second OK formats
    CHECK(host.formats == 1);
    // Wi-Fi comes while the screen is open: the list is read then. (Opened without Wi-Fi.)
    ui.key(Key::OkLong, now += 6000);
    ui.key(Key::Ok, now += 100);
    st.dataNews = DataNews::Unknown;
    ui.render(fb, st, now += 100);
    CHECK(ui.screen() == Ui::Screen::Card && host.dataChecks == 4);
    st.link = LinkKind::Wifi;
    ui.render(fb, st, now += 100);
    CHECK(host.dataChecks == 5);
    // And no card, no list.
    ui.key(Key::OkLong, now += 100);
    ui.key(Key::Ok, now += 100);
    st.cardMb = -1;
    ui.render(fb, st, now += 100);
    CHECK(host.dataChecks == 5 && !shows(tr(Str::DataLabel)));
    fb.traceText(nullptr);
}

// The map's place names follow the language at once, wherever the change comes
// from: the frame after a change is the frame of a device started in it.
// Runways: only the sizes the style asks for, each over a dark edge; a dotted
// line out of the ends of the long ones, and only out of the ends that are
// ends; no square for the airport they belong to.
static void testRunways() {
    const std::vector<uint8_t> bytes = detailedMap(0, false, true);
    MemoryMapSource src(bytes.data(), uint32_t(bytes.size()));
    Basemap map;
    CHECK(map.open(&src));
    std::vector<Color> px(kScreenW * kScreenH, 0);
    Canvas c(px.data(), kScreenW, kScreenH);
    MapStyle style;
    style.runway = hex(0xFF00FF);  // unlike anything else in the picture, the codes of the airports too
    style.approach = hex(0x00FF00);
    // Where a point of the tile is in the world. The tile's points count from
    // its edges: its middle falls between two of them.
    const double unit = 180.0 / 65535.0;
    auto where = [&](int du, int dv) { return LatLon{-(dv + 0.5) * unit, 90 + (du + 0.5) * unit}; };
    View v;
    v.center = where(200, 200);  // the middle of the long runway
    v.widthKm = 20;
    auto at = [&](int du, int dv, int& x, int& y) {
        float fx, fy;
        v.toScreen(where(du, dv), fx, fy);
        x = int(std::lround(fx));
        y = int(std::lround(fy));
    };
    auto is = [&](int du, int dv, int dx, int dy, Color col) {  // dx, dy: pixels from that point
        int x, y;
        at(du, dv, x, y);
        return px[(y + dy) * kScreenW + x + dx] == col;
    };
    auto count = [&](Color col) { return int(std::count(px.begin(), px.end(), col)); };

    map.render(c, v, style);
    CHECK(count(style.runway) == 0 && count(style.approach) == 0);  // not unless asked for
    style.maxRunwaySize = 0;
    map.render(c, v, style);
    CHECK(is(200, 200, 0, 0, style.runway) && is(181, 230, 0, 0, style.runway));
    CHECK(!is(200, 185, 0, 0, style.runway) && !is(223, 212, 0, 0, style.runway));
    CHECK(is(200, 200, 0, -1, style.halo) && is(200, 200, 0, 1, style.halo));  // a dark edge: seen on land and on a town
    CHECK(!is(200, 220, 0, 0, style.runway));  // the element with three points
    style.maxRunwaySize = 1;
    map.render(c, v, style);
    CHECK(is(200, 185, 0, 0, style.runway) && !is(223, 212, 0, 0, style.runway));
    style.maxRunwaySize = 2;
    map.render(c, v, style);
    CHECK(is(200, 185, 0, 0, style.runway) && is(223, 212, 0, 0, style.runway));
    const int thin = count(style.runway);
    style.runwayWidth = 2;
    map.render(c, v, style);
    CHECK(count(style.runway) > thin * 3 / 2);
    style.runwayWidth = 1;

    // The dotted lines: a dot every four pixels as far as asked, out of both
    // ends of the long runway; of the one cut by the tile's edge, only out of
    // the end that is one; none for the shorter runways.
    CHECK(count(style.approach) == 0);
    style.approachPx = 20;
    map.render(c, v, style);
    CHECK(is(210, 200, 8, 0, style.approach) && is(190, 200, -8, 0, style.approach));
    CHECK(is(210, 200, 16, 0, style.approach) && !is(210, 200, 24, 0, style.approach));
    CHECK(!is(210, 200, 6, 0, style.approach));
    CHECK(is(176, 230, -8, 0, style.approach) && !is(186, 230, 8, 0, style.approach));
    CHECK(!is(200, 180, 0, -8, style.approach) && !is(200, 190, 0, 8, style.approach));
    CHECK(count(style.approach) == 3 * 4);

    // An airport's code has its square, unless its runways are there to say where it is.
    style.maxAirportRank = 6;
    auto squares = [&](float marksPx, bool& among, bool& apart) {
        style.runwayMarksPx = marksPx;
        map.render(c, v, style);
        map.renderLabels(c, v, style);
        among = is(200, 206, 0, 0, style.airport);
        apart = is(215, 185, 0, 0, style.airport);
        int x, y;
        at(200, 206, x, y);
        return !map.labelAreaFree(x, y, x + 1, y + 1);  // the code is there either way
    };
    bool among, apart;
    CHECK(squares(0, among, apart) && among && apart);
    CHECK(squares(16, among, apart) && !among && apart);
    style.maxRunwaySize = -1;  // no runways drawn: the square again
    CHECK(squares(16, among, apart) && among && apart);

    // On the device: the setting chooses, and a change made in the strip under
    // the map is in the next frame.
    Settings s;
    s.setDefaults();
    s.places[0].pos = where(200, 184);  // to the north: the place's mark is not on the runway
    s.zoom = 5;  // 20 km across
    Traffic t;
    RouteCache routes;
    RecordingHost host;
    Ui ui(s, t, routes, &map, host);
    Status st;
    st.link = LinkKind::Wifi;
    st.hasData = true;
    uint32_t now = 1000;
    v = ui.view();
    const MapStyle shown;
    auto frame = [&]() { ui.render(c, st, now += 100); };
    frame();
    CHECK(s.runways == Runways::Approach);
    CHECK(is(205, 200, 0, 0, shown.runway) && is(210, 200, 8, 0, shown.approach));
    CHECK(!is(200, 206, 0, 0, shown.airport) && is(215, 185, 0, 0, shown.airport));
    ui.key(Key::OkLong, now += 100);
    ui.key(Key::Right, now += 100);
    ui.key(Key::Right, now += 100);
    ui.key(Key::Ok, now += 100);     // the strip, on the filter
    ui.key(Key::Left, now += 100);   // round to its last: the runways
    CHECK(ui.screen() == Ui::Screen::Look);
    ui.key(Key::Ok, now += 100);
    frame();
    CHECK(s.runways == Runways::Off);
    CHECK(!is(205, 200, 0, 0, shown.runway) && !is(210, 200, 8, 0, shown.approach) && is(200, 206, 0, 0, shown.airport));
    ui.key(Key::Ok, now += 100);
    frame();
    CHECK(s.runways == Runways::On);
    CHECK(is(205, 200, 0, 0, shown.runway) && !is(210, 200, 8, 0, shown.approach) && !is(200, 206, 0, 0, shown.airport));
    // From the app or the console too.
    s.runways = Runways::Approach;
    ui.invalidate();
    frame();
    CHECK(is(210, 200, 8, 0, shown.approach));
    // Wider, the short runway is left out; the long one stays, with its lines.
    ui.key(Key::OkLong, now += 100);
    ui.key(Key::Left, now += 100);
    ui.key(Key::Left, now += 100);
    frame();
    v = ui.view();
    CHECK(s.zoom == 3 && is(205, 200, 0, 0, shown.runway) && !is(223, 212, 0, 0, shown.runway));
    CHECK(is(210, 200, 8, 0, shown.approach) && is(200, 206, 0, 0, shown.airport));  // and the square: the runway is a few pixels

    // The rest of an airport's ground: not unless asked for, the terminal only
    // with the taxiways, and nothing an older style would not draw.
    {
        MapStyle ground;
        ground.maxRunwaySize = 2;
        ground.runway = hex(0xFF00FF);
        ground.apron = hex(0x00FFFF);
        ground.terminal = hex(0xFFFF00);
        ground.taxiway = hex(0xFF8000);
        v = View();
        v.center = where(155, 165);
        v.widthKm = 5;
        auto thick = [&](int du, int dv, Color col) {  // how many pixels of that colour, one above the other, around that point
            int x, y, n = 0;
            at(du, dv, x, y);
            for (int dy = -8; dy <= 8; ++dy) n += px[(y + dy) * kScreenW + x] == col;
            return n;
        };
        map.render(c, v, ground);
        CHECK(count(ground.apron) == 0 && count(ground.terminal) == 0 && count(ground.taxiway) == 0);
        CHECK(thick(155, 172, ground.runway) == 1);
        ground.showAprons = true;
        map.render(c, v, ground);
        CHECK(is(158, 164, 0, 0, ground.apron) && is(154, 162, 0, 0, ground.apron) && !is(155, 167, 0, 0, ground.apron));
        CHECK(count(ground.terminal) == 0 && count(ground.taxiway) == 0);
        ground.showTaxiways = true;
        map.render(c, v, ground);
        CHECK(is(158, 164, 0, 0, ground.apron) && is(154, 162, 0, 0, ground.terminal) && is(155, 168, 0, 0, ground.taxiway));
        CHECK(thick(155, 168, ground.taxiway) == 1);
        ground.showAprons = false;  // the taxiways alone: no terminal without its apron
        map.render(c, v, ground);
        CHECK(count(ground.apron) == 0 && count(ground.terminal) == 0 && is(155, 168, 0, 0, ground.taxiway));

        // A runway as wide as it is: 75 m at 39 m to a pixel, at 20, at 200 (never less than a pixel).
        ground.runwayMetersPerPx = 5000.0f / kScreenW;
        map.render(c, v, ground);
        CHECK(thick(155, 172, ground.runway) == 2);
        ground.runwayMetersPerPx = 20;
        map.render(c, v, ground);
        CHECK(thick(155, 172, ground.runway) == 4);
        ground.runwayMetersPerPx = 200;
        map.render(c, v, ground);
        CHECK(thick(155, 172, ground.runway) == 1);
        // One whose width the map does not know is taken as wide as most of its size: 45 m for a long one.
        v.center = where(200, 200);
        ground.runwayMetersPerPx = 10;
        map.render(c, v, ground);
        CHECK(thick(200, 200, ground.runway) == 5);
    }

    // On the device: the aprons from the 10 km view, the taxiways and the terminals from the 5 km one.
    {
        Settings near;
        near.setDefaults();
        near.places[0].pos = where(155, 170);  // the place's mark between the taxiway and the runway
        Ui closer(near, t, routes, &map, host);
        auto look = [&](int zoom) {
            near.zoom = uint8_t(zoom);
            closer.invalidate();
            closer.render(c, st, now += 100);
            v = closer.view();
        };
        look(5);
        CHECK(count(shown.apron) == 0 && count(shown.taxiway) == 0 && count(shown.terminal) == 0);
        look(6);
        CHECK(std::lround(v.widthKm) == 10);
        CHECK(is(158, 164, 0, 0, shown.apron) && count(shown.taxiway) == 0 && count(shown.terminal) == 0);
        look(7);
        CHECK(std::lround(v.widthKm) == 5);
        CHECK(is(158, 164, 0, 0, shown.apron) && is(154, 162, 0, 0, shown.terminal) && is(152, 168, 0, 0, shown.taxiway));
        CHECK(is(152, 172, 0, 0, shown.runway));
        near.runways = Runways::Off;  // the setting takes the whole of the ground away
        look(7);
        CHECK(count(shown.apron) == 0 && count(shown.taxiway) == 0 && count(shown.terminal) == 0 && count(shown.runway) == 0);
        near.zoom = 7;
        closer.key(Key::Right, now += 100);  // the closest there is
        CHECK(near.zoom == 7);
    }
    setLanguage(Language::English);
}

static void testMapLanguage() {
    const std::vector<uint8_t> bytes = detailedMap();
    MemoryMapSource src(bytes.data(), uint32_t(bytes.size()));
    Basemap map;
    CHECK(map.open(&src));
    auto frame = [&](Language first, Language then) {
        Settings s;
        s.setDefaults();
        s.places[0].pos = {0, 90};  // the middle of the map's close tile, among its towns
        s.activePlace = 0;
        s.zoom = kZoomCount - 1;
        s.language = first;
        Traffic t;
        RouteCache routes;
        RecordingHost host;
        Ui ui(s, t, routes, &map, host);
        std::vector<Color> px(kScreenW * kScreenH, 0);
        Canvas fb(px.data(), kScreenW, kScreenH);
        Status st;
        st.link = LinkKind::Wifi;
        st.hasData = true;
        st.version = "test";
        ui.render(fb, st, 1000);
        s.language = then;  // as the phone or the console sets it: nothing else is told
        ui.render(fb, st, 2000);
        return px;
    };
    CHECK(frame(Language::English, Language::Italian) == frame(Language::Italian, Language::Italian));
    CHECK(frame(Language::Italian, Language::English) == frame(Language::English, Language::English));
    setLanguage(Language::English);
}

static void testProviders() {
    const uint64_t s = 1000;  // one second in milliseconds
    const uint64_t t0 = 5000 * s;
    enum { kFi, kLol };

    // The first is asked as long as it answers.
    ProviderChoice c(2);
    CHECK(c.count() == 2 && c.pick(t0) == kFi);
    c.report(kFi, 200, true, 0, t0);
    CHECK(c.pick(t0) == kFi && c.restingSec(kFi, t0) == 0);

    // Two failures are not enough to leave it; a good answer starts the count again.
    c.report(kFi, 0, false, 0, t0);
    c.report(kFi, 503, false, 0, t0 + 8 * s);
    CHECK(c.pick(t0 + 16 * s) == kFi);
    c.report(kFi, 200, true, 0, t0 + 16 * s);
    c.report(kFi, 0, false, 0, t0 + 24 * s);
    c.report(kFi, 200, false, 0, t0 + 32 * s);  // an answer that was not a list of aircraft
    CHECK(c.pick(t0 + 40 * s) == kFi);
    // The third in a row: a minute of rest, the other one meanwhile, then back.
    c.report(kFi, 404, false, 0, t0 + 40 * s);
    CHECK(c.pick(t0 + 40 * s) == kLol);
    CHECK(c.restingSec(kFi, t0 + 40 * s) == 60);
    CHECK(c.pick(t0 + 99 * s) == kLol);
    CHECK(c.pick(t0 + 100 * s) == kFi);

    // "Too many requests": left alone for as long as it asks (adsb.lol: until its day starts again).
    ProviderChoice q(2);
    q.report(kFi, 429, false, 54412, t0);
    CHECK(q.pick(t0) == kLol);
    CHECK(q.restingSec(kFi, t0) == 54412);
    CHECK(q.pick(t0 + 54411 * s) == kLol);
    CHECK(q.pick(t0 + 54412 * s) == kFi);
    // Not said: a quarter of an hour. Never less than ten seconds, never more than a day.
    q.report(kLol, 429, false, 0, t0);
    CHECK(q.restingSec(kLol, t0) == 15 * 60);
    q.report(kLol, 429, false, 2, t0);
    CHECK(q.restingSec(kLol, t0) == 10);
    q.report(kLol, 429, false, 10 * 24 * 3600, t0);
    CHECK(q.restingSec(kLol, t0) == 24 * 3600);
    // Both resting: nobody is asked; the first to wake up is.
    CHECK(q.pick(t0 + 1000 * s) == -1);
    CHECK(q.pick(t0 + 54412 * s) == kFi);

    // Out of range: ignored. At least one service, at most kMax.
    q.report(7, 429, false, 100, t0);
    q.report(-1, 0, false, 0, t0);
    CHECK(ProviderChoice(0).count() == 1 && ProviderChoice(9).count() == ProviderChoice::kMax);
    CHECK(q.restingSec(7, t0) == 0);

    // What the answer says about waiting.
    CHECK(waitFromHeaders("120", nullptr, 0) == 120);
    CHECK(waitFromHeaders(nullptr, "54412", 0) == 54412);
    CHECK(waitFromHeaders(" 30 ", nullptr, 0) == 30);
    CHECK(waitFromHeaders(nullptr, "300, 300;w=86400", 0) == 300);
    CHECK(waitFromHeaders("Wed, 21 Oct 2026 07:28:00 GMT", "300", 0) == 300);  // the date is not read
    CHECK(waitFromHeaders("90", "300", 0) == 90);                             // Retry-After first
    CHECK(waitFromHeaders(nullptr, "1796540000", 1796539400) == 600);         // a time in Unix seconds
    CHECK(waitFromHeaders(nullptr, "1796540000", 0) == 0);                    // ... without a clock
    CHECK(waitFromHeaders(nullptr, "1796540000", 1796549999) == 0);           // ... already past
    CHECK(waitFromHeaders("12abc", "x", 0) == 0);
    CHECK(waitFromHeaders(nullptr, "99999999999", 0) == 0);
    CHECK(waitFromHeaders(nullptr, nullptr, 0) == 0);
    CHECK(waitFromHeaders("", "", 0) == 0);
}

static void testPhoneLink() {
    const uint32_t min = 60 * 1000;
    PhoneNeeds home;  // at home: the Wi-Fi delivers, nothing else asks for the phone
    home.wifiDelivers = true;

    // Just switched on: on for five minutes whatever happens, then off.
    PhoneLink link;
    CHECK(link.needed(home, 0));
    CHECK(link.needed(home, 5 * min - 1));
    CHECK(!link.needed(home, 5 * min));
    CHECK(!link.needed(home, 60 * min));

    // The user wants it always on.
    PhoneNeeds always = home;
    always.always = true;
    CHECK(link.needed(always, 61 * min));

    // The menu was opened: on while it is open and for three minutes after.
    PhoneLink door;
    PhoneNeeds open = home;
    open.doorOpen = true;
    CHECK(!door.needed(home, 10 * min));
    CHECK(door.needed(open, 10 * min + 1000));
    CHECK(door.needed(home, 13 * min));
    CHECK(!door.needed(home, 13 * min + 2000));

    // Away from home the phone carries the aircraft; back home it is let go after a while.
    PhoneLink away;
    PhoneNeeds noWifi;
    CHECK(away.needed(noWifi, 20 * min));
    CHECK(away.needed(home, 22 * min));
    CHECK(!away.needed(home, 23 * min + 1000));

    // A pairing code on the display.
    PhoneLink pairing;
    PhoneNeeds code = home;
    code.pairing = true;
    CHECK(pairing.needed(code, 30 * min));

    // Following the phone: needed until it has said where we are, then no more
    // (the position holds for as long as the Wi-Fi network stays the same).
    PhoneLink follow;
    PhoneNeeds following = home;
    following.followPhone = true;
    CHECK(follow.needed(following, 40 * min));
    following.positionHolds = true;
    CHECK(follow.needed(following, 41 * min));         // three minutes of patience
    CHECK(!follow.needed(following, 43 * min + 1000));
    following.positionHolds = false;                    // the Wi-Fi was joined again
    CHECK(follow.needed(following, 50 * min));

    // The phone speaks: on for three more minutes. Also when its word arrives
    // on another task a moment after the clock was read.
    PhoneLink talk;
    CHECK(!talk.needed(home, 70 * min));
    talk.spoke(70 * min + 500);
    CHECK(talk.needed(home, 70 * min + 400));
    CHECK(talk.needed(home, 72 * min));
    CHECK(!talk.needed(home, 73 * min + 1000));
}

static void testFormat() {
    char b[24];
    Aircraft a = plane(1, 0, 0, 432.4f, 0);
    a.altFt = 21400;
    a.vrateFpm = 1790;
    fmt::altitudeShort(a, Units::Aviation, b, sizeof b);
    CHECK(!std::strcmp(b, "FL214"));
    fmt::altitudeLong(a, Units::Aviation, b, sizeof b);
    CHECK(!std::strcmp(b, "21400 FT"));
    fmt::altitudeLong(a, Units::Metric, b, sizeof b);
    CHECK(!std::strcmp(b, "6523 M"));
    fmt::speed(a, Units::Aviation, b, sizeof b);
    CHECK(!std::strcmp(b, "432 KT"));
    fmt::speed(a, Units::Metric, b, sizeof b);
    CHECK(!std::strcmp(b, "801 KM/H"));
    fmt::verticalRate(a, Units::Aviation, b, sizeof b);
    CHECK(!std::strcmp(b, "1800 FT/MIN"));
    a.vrateFpm = -730;
    fmt::verticalRate(a, Units::Aviation, b, sizeof b);
    CHECK(!std::strcmp(b, "750 FT/MIN"));
    fmt::distance(4.26, Units::Aviation, b, sizeof b);
    CHECK(!std::strcmp(b, "4.3 KM"));
    fmt::distance(185.2, Units::Nautical, b, sizeof b);
    CHECK(!std::strcmp(b, "100 NM"));
    a.altFt = 4200;
    fmt::altitudeShort(a, Units::Aviation, b, sizeof b);
    CHECK(!std::strcmp(b, "4200 FT"));
    a.altFt = -36;  // pressure altitude just below zero on short final
    fmt::altitudeLong(a, Units::Aviation, b, sizeof b);
    CHECK(!std::strcmp(b, "0 FT"));

    // City names: trimmed when stored, translated when shown.
    char city[17] = "Bordeaux/M";
    trimCityName(city, sizeof city);
    CHECK(!std::strcmp(city, "Bordeaux"));
    std::strcpy(city, "Paris (Roissy)");
    trimCityName(city, sizeof city);
    CHECK(!std::strcmp(city, "Paris"));
    setLanguage(Language::English);
    CHECK(!std::strcmp(cityName("Munich"), "Munich"));
    setLanguage(Language::Italian);
    CHECK(!std::strcmp(cityName("Munich"), "MONACO"));
    CHECK(!std::strcmp(cityName("Frankfurt am Mai"), "FRANCOFORTE"));  // as cut by the 16-character field
    CHECK(!std::strcmp(cityName("Palermo"), "Palermo"));
    setLanguage(Language::English);

    fmt::age(75, b, sizeof b);
    CHECK(!std::strcmp(b, "DATA FROM 75 S AGO"));
    fmt::age(600, b, sizeof b);
    CHECK(!std::strcmp(b, "DATA FROM 10 MIN AGO"));
    setLanguage(Language::Italian);
    fmt::age(75, b, sizeof b);
    CHECK(!std::strcmp(b, "DATI DI 75 S FA"));
    setLanguage(Language::English);
    // The age alone: seconds, then minutes, then hours, never more than three digits.
    fmt::ageShort(119, b, sizeof b);
    CHECK(!std::strcmp(b, "119 S"));
    fmt::ageShort(120, b, sizeof b);
    CHECK(!std::strcmp(b, "2 MIN"));
    fmt::ageShort(120 * 60 - 1, b, sizeof b);
    CHECK(!std::strcmp(b, "119 MIN"));
    fmt::ageShort(120 * 60, b, sizeof b);
    CHECK(!std::strcmp(b, "2 H"));
    fmt::ageShort(0xFFFFFFFFu, b, sizeof b);
    CHECK(!std::strcmp(b, "999 H"));
}

// -------------------------------------------------------------------- keys --

// The lines of the keys held as given for a while: what the reader says.
static std::vector<KeyEvent> hold(KeyReader& keys, bool left, bool ok, bool right, int ms) {
    std::vector<KeyEvent> said;
    KeyEvent out[KeyReader::kMaxEvents];
    for (int t = 0; t < ms; t += KeyReader::kTickMs) {
        const int n = keys.tick(left, ok, right, out);
        said.insert(said.end(), out, out + n);
    }
    return said;
}

static void testKeys() {
    using Events = std::vector<KeyEvent>;
    KeyReader keys;
    keys.begin(false, false, false);
    CHECK(keys.idle());

    // A side key, tapped: told as it is let go. Shorter than a bounce: nothing.
    CHECK(hold(keys, true, false, false, 60).empty() && !keys.idle());
    CHECK(hold(keys, false, false, false, 60) == Events{KeyEvent::Left});
    CHECK(keys.idle());
    CHECK(hold(keys, false, false, true, 20).empty());
    CHECK(hold(keys, false, false, false, 100).empty() && keys.idle());

    // Held: told after the short wait for the other key, then again and again.
    CHECK(hold(keys, false, false, true, 100).empty());
    CHECK(hold(keys, false, false, true, 100) == Events{KeyEvent::Right});
    CHECK(hold(keys, false, false, true, 400).empty());
    CHECK(hold(keys, false, false, true, 500) == (Events{KeyEvent::Right, KeyEvent::Right}));
    CHECK(hold(keys, false, false, false, 100).empty());

    // Both side keys, one a little after the other: one key of its own, said
    // once however long they stay down, and nothing as they come up one by one.
    CHECK(hold(keys, true, false, false, 60).empty());
    CHECK(hold(keys, true, false, true, 2000) == Events{KeyEvent::Sides});
    CHECK(hold(keys, false, false, true, 1000).empty());
    CHECK(hold(keys, false, false, false, 100).empty() && keys.idle());
    // The second long after the first: two keys.
    CHECK(hold(keys, true, false, false, 200) == Events{KeyEvent::Left});
    CHECK(hold(keys, true, false, true, 200) == Events{KeyEvent::Right});
    CHECK(hold(keys, false, false, false, 100).empty());

    // OK: told as it is let go; held, it is another key, and held longer the power one.
    CHECK(hold(keys, false, true, false, 200).empty());
    CHECK(hold(keys, false, false, false, 100) == Events{KeyEvent::Ok});
    CHECK(hold(keys, false, true, false, 1000) == Events{KeyEvent::OkLong});
    CHECK(hold(keys, false, true, false, 2500) == Events{KeyEvent::PowerHold});
    CHECK(hold(keys, false, false, false, 100).empty());

    // Keys down at the start say nothing, not even when let go; then they work.
    KeyReader woken;
    woken.begin(true, true, false);
    CHECK(!woken.idle());
    CHECK(hold(woken, true, true, false, 4000).empty());
    CHECK(hold(woken, false, false, false, 100).empty() && woken.idle());
    CHECK(hold(woken, false, true, false, 100).empty());
    CHECK(hold(woken, false, false, false, 100) == Events{KeyEvent::Ok});
}

// ---------------------------------------------------------- no connection ---

// Without a connection the map stays in use: a line under the status bar says
// so, and the rest is as it was.
// The path an aircraft has flown, as the store keeps it from one report to the next.
static void testTrails() {
    struct Flight {
        uint32_t hex;
        LatLon pos;
        float trackDeg;
        std::vector<LatLon> was;  // where it was at each report, oldest first
    };
    constexpr float kEvery = 8;   // seconds between reports
    constexpr float kKt = 360;    // 0.1 NM a second
    Traffic t;
    Flight one{1, {42, 12}, 90, {}}, two{2, {43, 13}, 180, {}};
    auto report = [&](std::initializer_list<Flight*> flights) {
        t.beginSnapshot();
        for (Flight* f : flights) {
            t.add(plane(f->hex, f->pos.lat, f->pos.lon, kKt, f->trackDeg), 0);
            f->was.push_back(f->pos);
        }
        t.endSnapshot();
    };
    // `turnDeg` at each report is for the first of them: the others fly straight on.
    auto fly = [&](std::initializer_list<Flight*> flights, int reports, float turnDeg = 0) {
        for (int i = 0; i < reports; ++i) {
            t.advance(kEvery);
            (*flights.begin())->trackDeg += turnDeg;
            for (Flight* f : flights) {
                f->pos = advance(f->pos, f->trackDeg, double(kKt) * kKmPerNm * kEvery / 3600.0);
            }
            report(flights);
        }
    };
    // Where it really was `reportsAgo` reports ago.
    auto was = [](const Flight& f, int reportsAgo) { return f.was[f.was.size() - 1 - size_t(reportsAgo)]; };
    TrailSample out[Traffic::kTrailSamples];

    // No path yet: only where it is.
    report({&one, &two});
    CHECK(t.trail(*t.find(1), 600, out, Traffic::kTrailSamples) == 2 && out[1].ageSec == 0);
    LatLon p;
    CHECK(!t.trailAt(*t.find(1), 10, p));

    // Straight for 320 seconds: a point every 45 is enough, and any moment of
    // it is found along the line.
    fly({&one, &two}, 40);
    const Aircraft* a = t.find(1);
    int n = t.trail(*a, 1e6f, out, Traffic::kTrailSamples);
    CHECK(n >= 8 && n <= 11);
    CHECK(out[0].ageSec == 0 && distanceKm(out[0].pos, a->pos) == 0);
    for (int i = 1; i < n; ++i) CHECK(out[i].ageSec >= out[i - 1].ageSec);
    CHECK_NEAR(out[n - 1].ageSec, 320, 0.2);
    CHECK(t.trailAt(*a, 120, p) && distanceKm(p, was(one, 15)) < 0.02);
    CHECK(t.trailAt(*a, 100, p) && distanceKm(p, advance(was(one, 12), 90 + 180, double(kKt) * kKmPerNm * 4 / 3600)) < 0.02);
    CHECK(t.trailAt(*a, 319, p) && !t.trailAt(*a, 330, p));
    // Cut at a minute: the last sample is where it was then, exactly a minute old.
    n = t.trail(*a, 60, out, Traffic::kTrailSamples);
    CHECK(n >= 3 && out[n - 1].ageSec == 60 && distanceKm(out[n - 1].pos, advance(was(one, 7), 90 + 180, double(kKt) * kKmPerNm * 4 / 3600)) < 0.02);
    CHECK(t.trail(*a, 60, out, 2) == 2);  // no more than there is room for

    // A turn, half a circle at three degrees a second, then straight again:
    // every report of it is a point, so that the line bends where it did.
    fly({&one, &two}, 8, 22.5f);
    fly({&one, &two}, 4);
    a = t.find(1);
    for (int ago = 1; ago <= 13; ++ago) {
        CHECK(t.trailAt(*a, float(ago) * kEvery, p) && distanceKm(p, was(one, ago)) < 0.02);
    }
    // ... and the other one, straight all along, has not gained a point from it.
    CHECK(t.trail(*t.find(2), 1e6f, out, Traffic::kTrailSamples) <= 13);

    // An aircraft leaves the picture: the paths stay with their own aircraft.
    report({&two});
    CHECK(t.count() == 1 && t.find(1) == nullptr);
    CHECK(t.trailAt(*t.find(2), 96, p) && distanceKm(p, was(two, 13)) < 0.02);  // (13: this report came with no time passed)
    // Back in the picture at once, it starts a new one.
    one.was.clear();
    report({&two, &one});
    CHECK(!t.trailAt(*t.find(1), 5, p));
    CHECK(t.trailAt(*t.find(2), 96, p));

    // More bends than there are points: the oldest are forgotten, the newest stay right.
    // (A turn and a turn back between one report and the next are two bends, not none.)
    for (int i = 0; i < 30; ++i) {
        fly({&one, &two}, 1, 20);
        fly({&one, &two}, 1, -20);
    }
    a = t.find(1);
    n = t.trail(*a, 1e6f, out, Traffic::kTrailSamples);
    CHECK(n == Traffic::kTrailSamples);
    for (int ago : {1, 2, 3, 20, 32}) CHECK(t.trailAt(*a, float(ago) * kEvery, p) && distanceKm(p, was(one, ago)) < 0.02);
    CHECK(!t.trailAt(*a, 33 * kEvery, p));

    // Not heard of for more than two minutes (the display rested): what it
    // did meanwhile is not known, and no line is drawn across it.
    t.advance(Traffic::kTrailGapSec + 10);
    one.pos = advance(one.pos, 0, 30);
    report({&one, &two});
    CHECK(t.trail(*t.find(1), 1e6f, out, Traffic::kTrailSamples) == 2 && !t.trailAt(*t.find(1), 5, p));
    // A minute's silence is not that: the path goes on.
    fly({&one, &two}, 3);
    t.advance(60 - kEvery);
    fly({&one, &two}, 1);
    CHECK(t.trailAt(*t.find(1), 70, p));

    // An emptied store forgets them all.
    t.clear();
    report({&one});
    CHECK(!t.trailAt(*t.find(1), 5, p));
}

// The paths on the map: the selected aircraft's always, the others' as the setting says.
static void testTrailsOnTheMap() {
    using namespace theme;
    Settings s;
    s.setDefaults();
    s.zoom = 3;  // 75 km across: 360 kt are 19 pixels a minute
    Traffic t;
    RouteCache routes;
    RecordingHost host;
    Ui ui(s, t, routes, nullptr, host);
    std::vector<Color> px(kScreenW * kScreenH, 0);
    Canvas fb(px.data(), kScreenW, kScreenH);
    uint32_t now = 1000;
    Status st;
    st.link = LinkKind::Wifi;
    st.hasData = true;

    // One flies east just north of the place, the other is parked further north.
    const LatLon home = s.places[0].pos;
    constexpr int kReports = 38;  // five minutes of them, ending 10 km west of the place and 6 north
    LatLon pos = advance(advance(home, 0, 6), 270, 10 + 360 * kKmPerNm * 8 * (kReports - 1) / 3600);
    const Aircraft parked = [&] {
        Aircraft g = plane(0xB2, home.lat + 0.15, home.lon, 0, 0);
        g.onGround = true;
        return g;
    }();
    for (int i = 0; i < kReports; ++i) {
        if (i) {
            t.advance(8);
            pos = advance(pos, 90, 360 * kKmPerNm * 8 / 3600);
        }
        t.beginSnapshot();
        t.add(plane(0xB1, pos.lat, pos.lon, 360, 90), 0);
        t.add(parked, 0);
        t.endSnapshot();
    }
    const Color kOlder[] = {hex(0xD9A630), hex(0xB0892E), hex(0x86692A)};  // the shades only a path has
    auto older = [&] {
        int n = 0;
        for (Color c : px) n += c == kOlder[0] || c == kOlder[1] || c == kOlder[2];
        return n;
    };
    const View v = ui.view();
    float fx, fy;
    v.toScreen(pos, fx, fy);
    const int x = int(std::lround(fx)), y = int(std::lround(fy));
    auto whiteAhead = [&](int from, int to) {
        int n = 0;
        for (int d = from; d <= to; ++d) n += px[y * kScreenW + x + d] == kWhite;
        return n;
    };

    // As it starts: nothing is drawn until an aircraft is selected.
    ui.render(fb, st, now += 100);
    CHECK(older() == 0 && whiteAhead(10, 50) == 0);
    // A tail for every aircraft that flies: a minute of it here, 19 pixels.
    s.trails = Trails::All;
    ui.render(fb, st, now += 100);
    const int tail = older();
    CHECK(tail >= 12 && tail <= 16 && whiteAhead(10, 50) == 0);
    // Radar style: four dots behind, 24 seconds apart, each of its shade,
    // and a short dashed line ahead, a minute long.
    s.trails = Trails::Radar;
    ui.render(fb, st, now += 100);
    CHECK(older() >= 3 + 6 && older() <= 3 + 12 && whiteAhead(10, 50) == 0);
    CHECK(px[y * kScreenW + x - 8] == kAmber && px[y * kScreenW + x - 15] == kOlder[0]);
    CHECK(px[y * kScreenW + x - 23] == kOlder[1] && px[y * kScreenW + x - 30] == kOlder[2]);
    // (Its name is written above, clear of both: beside it in the other styles.)
    CHECK(px[y * kScreenW + x + 8] == kOlder[1] && px[y * kScreenW + x + 18] == kOlder[1]);
    CHECK(px[y * kScreenW + x + 21] != kOlder[1]);

    // Selected: its whole path behind (longer than a tail) and, in white, the
    // line ahead: three minutes of dashes, with a mark across at each.
    s.trails = Trails::Selected;
    ui.key(Key::Ok, now += 100);
    CHECK(ui.selected() == 0xB1);
    ui.render(fb, st, now += 100);
    CHECK(older() > tail + 5);
    CHECK(whiteAhead(10, 57) >= 34 && whiteAhead(10, 57) <= 44 && whiteAhead(59, 70) == 0);
    for (int minute = 1; minute <= 3; ++minute) {
        const int mx = x + int(std::lround(float(minute) * 360 * float(kKmPerNm) / 60 * v.pxPerKm()));
        CHECK(px[(y - 3) * kScreenW + mx] == kWhite && px[(y + 3) * kScreenW + mx] == kWhite);
        CHECK(px[(y - 3) * kScreenW + mx + 4] != kWhite);
    }
    // The same in the other styles: the selected aircraft loses nothing.
    const std::vector<Color> selected = px;
    s.trails = Trails::All;
    ui.render(fb, st, now += 100);
    CHECK(px == selected);

    // Another aircraft crosses the path a minute and a half back: the path
    // of the selected one goes over it, a tail of its own stays under it.
    {
        LatLon behind;
        CHECK(t.trailAt(*t.find(0xB1), 90, behind));
        float bx, by;
        v.toScreen(behind, bx, by);
        const int cx = int(std::lround(bx)), cy = int(std::lround(by));
        t.beginSnapshot();
        t.add(plane(0xB1, pos.lat, pos.lon, 360, 90), 0);
        t.add(parked, 0);
        t.add(plane(0xB3, behind.lat, behind.lon, 250, 0), 0);
        t.endSnapshot();
        ui.render(fb, st, now += 100);
        CHECK(px[cy * kScreenW + cx] == kOlder[0]);      // the path, in the shade of its second quarter
        CHECK(px[(cy - 2) * kScreenW + cx] == kAmber);   // ... over the icon
        CHECK(px[(cy + 1) * kScreenW + cx + 12] == kBar && px[(cy - 1) * kScreenW + cx + 12] == kBar);  // its dark edge
        ui.key(Key::OkLong, now += 100);
        ui.render(fb, st, now += 100);
        CHECK(px[cy * kScreenW + cx] == kAmber);         // nobody selected: the icon is whole
        ui.key(Key::Ok, now += 100);
        t.beginSnapshot();
        t.add(plane(0xB1, pos.lat, pos.lon, 360, 90), 0);
        t.add(parked, 0);
        t.endSnapshot();
    }

    // The one on the ground goes nowhere that can be told.
    s.trails = Trails::Selected;
    ui.key(Key::Right, now += 100);
    CHECK(ui.selected() == 0xB2);
    ui.render(fb, st, now += 100);
    CHECK(older() == 0);
    int white = 0;
    for (Color c : px) white += c == kWhite;
    ui.key(Key::OkLong, now += 100);
    CHECK(white > 0);  // (its ring)
}

static void testNoLinkNotice() {
    using namespace theme;
    Settings s;
    s.setDefaults();
    s.zoom = 2;
    Traffic t;
    RouteCache routes;
    RecordingHost host;
    Ui ui(s, t, routes, nullptr, host);
    std::vector<Color> px(kScreenW * kScreenH, 0);
    Canvas fb(px.data(), kScreenW, kScreenH);
    uint32_t now = 1000;
    Status st;
    st.link = LinkKind::Wifi;
    st.hasData = true;
    ui.render(fb, st, now += 100);

    auto row = [&](int y, Color c) {
        for (int x = 0; x < kScreenW; ++x) {
            if (px[y * kScreenW + x] != c) return false;
        }
        return true;
    };
    const int lineEnd = kBarH + kNoticeH;  // the first row under the line
    const View v = ui.view();
    const LatLon home = s.places[0].pos;
    const Aircraft middle = plane(0xC1, home.lat - 0.05, home.lon, 0, 90);
    t.beginSnapshot();
    t.add(middle, 0);
    t.endSnapshot();
    ui.render(fb, st, now += 100);
    const std::vector<Color> linked = px;
    CHECK(!row(lineEnd - 1, kWarn));

    // The line, and under it the same picture: nothing is darkened or covered.
    st.link = LinkKind::None;
    st.dataAgeSec = 130;
    ui.render(fb, st, now += 100);
    CHECK(row(lineEnd - 1, kWarn));
    CHECK(std::equal(px.begin() + lineEnd * kScreenW, px.end(), linked.begin() + lineEnd * kScreenW));

    // The keys still work, on what is in sight: an aircraft in the rows the
    // line takes is not, and cannot be chosen until the line goes.
    t.beginSnapshot();
    t.add(middle, 0);
    t.add(plane(0xC2, home.lat + (kMapCy - (kBarH + 9)) / v.pxPerDegLat(), home.lon, 0, 90), 0);
    t.endSnapshot();
    ui.render(fb, st, now += 100);
    ui.key(Key::Ok, now += 100);
    CHECK(ui.selected() == 0xC1);
    ui.key(Key::Right, now += 100);
    CHECK(ui.selected() == 0xC1);
    ui.render(fb, st, now += 100);
    CHECK(row(lineEnd - 1, kWarn) && row(kScreenH - kStripH, kAmber));  // its strip, as bright as ever

    // A file coming to the card has its line under this one.
    st.cardIncomingPct = 50;
    ui.render(fb, st, now += 100);
    CHECK(px[lineEnd * kScreenW] == kAmber && px[lineEnd * kScreenW + kScreenW - 1] == kRule);
    st.cardIncomingPct = -1;

    // The connection is back: no line, and the other aircraft can be chosen.
    st.link = LinkKind::Wifi;
    st.dataAgeSec = 0;
    ui.render(fb, st, now += 100);
    CHECK(!row(lineEnd - 1, kWarn));
    ui.key(Key::Right, now += 100);
    CHECK(ui.selected() == 0xC2);
    st.link = LinkKind::None;  // ... and lost while that one is chosen: it is let go
    ui.render(fb, st, now += 100);
    CHECK(ui.selected() == 0);

    // Wi-Fi being joined for the first time has its own note, not the line; a
    // new device, which knows no network, has the line, saying what to do.
    st.hasData = false;
    st.wifiConnecting = true;
    ui.render(fb, st, now += 100);
    CHECK(!row(lineEnd - 1, kWarn));
    st.wifiConnecting = false;
    ui.render(fb, st, now += 100);
    CHECK(row(lineEnd - 1, kWarn));
}

// ------------------------------------------------------------ text fits ------

// Whether every text in `boxes` lies on the screen with at least two blank
// columns between it and any other; says which do not. Empties `boxes`.
static bool textsClear(std::vector<TextBox>& boxes, const char* where) {
    bool ok = true;
    for (size_t i = 0; i < boxes.size(); ++i) {
        const TextBox& a = boxes[i];
        if (a.x0 < 0 || a.y0 < 0 || a.x1 >= kScreenW || a.y1 >= kScreenH) {
            std::printf("  %s: \"%s\" runs off the screen\n", where, a.text.c_str());
            ok = false;
        }
        for (size_t j = i + 1; j < boxes.size(); ++j) {
            const TextBox& b = boxes[j];
            if (a.text == b.text) continue;  // a text and its halo
            if (a.x0 <= b.x1 + 2 && b.x0 <= a.x1 + 2 && a.y0 <= b.y1 && b.y0 <= a.y1) {
                std::printf("  %s: \"%s\" runs into \"%s\"\n", where, a.text.c_str(), b.text.c_str());
                ok = false;
            }
        }
    }
    boxes.clear();
    return ok;
}

// Every text of every language fits where it is drawn. Each screen is drawn in
// each of its states, with the longest values the device can meet.
static void testTextFits() {
    for (uint8_t language = 0; language < uint8_t(Language::Count); ++language) {
        Settings s;
        s.setDefaults();
        s.language = Language(language);
        std::memset(s.places[0].name, 'W', Place::kNameMax);  // as wide as a place's name can be
        Traffic t;
        RouteCache routes;
        RecordingHost host;
        Ui ui(s, t, routes, nullptr, host);
        std::vector<Color> px(kScreenW * kScreenH, 0);
        Canvas fb(px.data(), kScreenW, kScreenH);
        std::vector<TextBox> boxes;
        fb.traceText(&boxes);
        uint32_t now = 1000;
        Status st;
        st.version = "0.10.12-dirty-abcdef";
        st.ssid = "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW";
        st.ip = "255.255.255.255";
        st.batteryPct = 100;
        auto look = [&](const char* what) {
            ui.render(fb, st, now += 100);
            char where[80];
            std::snprintf(where, sizeof where, "%s, %s", languageName(Language(language)), what);
            CHECK(textsClear(boxes, where));
        };

        // The map: no link, old data, no data yet, nothing to choose.
        st.link = LinkKind::None;
        st.wifiConnecting = true;
        look("joining Wi-Fi");
        st.wifiConnecting = false;
        look("no link, no data ever");
        st.hasData = true;
        st.dataAgeSec = 119;
        look("no link, data seconds old");
        st.dataAgeSec = 120 * 60 - 1;  // the widest age there is: "119 MIN"
        look("no link, data minutes old");
        st.dataAgeSec = 999 * 3600;
        look("no link, data hours old");
        st.dataAgeSec = 999 * 60;
        st.link = LinkKind::Wifi;
        look("old data");
        st.hasData = false;
        look("loading");
        st.hasData = true;
        st.dataAgeSec = 0;
        ui.key(Key::Ok, now += 100);
        look("nothing to choose");
        now += 2000;  // the note goes

        // Aircraft: one in an emergency, then one passing overhead; one on the ground, chosen.
        const LatLon home = s.places[0].pos;
        Aircraft high = plane(0xB1, home.lat + 0.05, home.lon, 999, 90);
        std::strcpy(high.callsign, "WMT1234W");
        std::strcpy(high.type, "B77W");
        std::strcpy(high.reg, "VP-WWWWW");
        high.altFt = 45000;
        high.vrateFpm = -6000;
        high.emergency = 3;
        Aircraft close = plane(0xB2, home.lat + 0.01, home.lon, 300, 180);
        std::strcpy(close.callsign, "MWM5678M");
        close.altFt = 3000;
        Aircraft ground = plane(0xB3, home.lat - 0.005, home.lon, 35, 0);
        std::strcpy(ground.callsign, "WWW9999W");
        ground.onGround = true;
        t.beginSnapshot();
        t.add(high, 0);
        t.add(ground, 0);
        t.endSnapshot();
        look("an emergency");
        now += 7000;
        t.beginSnapshot();
        t.add(high, 0);
        t.add(close, 0);
        t.add(ground, 0);
        t.endSnapshot();
        look("an aircraft overhead");
        now += 4000;
        CHECK(host.emergencies == 1 && host.overheads == 1);
        ui.key(Key::Ok, now += 100);  // the nearest: the one on the ground
        CHECK(ui.selected() == 0xB3);
        for (Units u : {Units::Aviation, Units::Metric, Units::Nautical}) {
            s.units = u;
            look("an aircraft on the ground, chosen");
        }
        while (ui.selected() != 0xB1 && now < 100000) ui.key(Key::Right, now += 100);
        for (Units u : {Units::Aviation, Units::Metric, Units::Nautical}) {
            s.units = u;
            look("an aircraft in flight, chosen");
        }

        // The details of a flight: its route being looked for, known, not found.
        ui.key(Key::Ok, now += 100);
        CHECK(ui.screen() == Ui::Screen::Detail && ui.selected() == 0xB1);
        for (Units u : {Units::Aviation, Units::Metric, Units::Nautical}) {
            s.units = u;
            look("details, route being looked for");
        }
        Route r;
        std::strcpy(r.callsign, "WMT1234W");
        std::strcpy(r.from, "FRA");
        std::strcpy(r.to, "SKG");
        std::strcpy(r.fromName, "Frankfurt am Mai");  // as cut by the 16-character field
        std::strcpy(r.toName, "Thessaloniki");
        r.state = Route::State::Known;
        routes.put(r);
        look("details, route known");
        // Its two airports known: a page about the way, with the widest it can say.
        {
            const Aircraft* chosen = nullptr;
            for (int i = 0; i < t.count(); ++i) {
                if (t.at(i).hex == 0xB1) chosen = &t.at(i);
            }
            CHECK(chosen != nullptr);
            const LatLon at = chosen ? chosen->pos : LatLon{};
            r.hasAirports = true;  // it flies east: thousands of kilometres behind it and before it
            r.fromPos = {at.lat - 10, at.lon - 70};
            r.toPos = {at.lat - 20, at.lon + 80};
            routes.put(r);
            look("details, with the route's page after them");
            ui.key(Key::Right, now += 100);
            CHECK(ui.screen() == Ui::Screen::Route);
            const bool hadTime = st.timeValid;
            const uint8_t hour = st.hour, minute = st.minute;
            for (bool clock : {false, true}) {
                st.timeValid = clock;
                st.hour = 20;
                st.minute = 0;
                for (Units u : {Units::Aviation, Units::Metric, Units::Nautical}) {
                    s.units = u;
                    look("the route's page, a long way");
                }
            }
            r.toPos = advance(at, 90, 5);
            routes.put(r);
            look("the route's page, nearly there");
            st.timeValid = hadTime;
            st.hour = hour;
            st.minute = minute;
            ui.key(Key::Left, now += 100);
            CHECK(ui.screen() == Ui::Screen::Detail);
        }
        r.state = Route::State::NotFound;
        routes.put(r);
        look("details, route unknown");
        ui.key(Key::OkLong, now += 100);  // back to the map, nothing chosen

        // The aircraft's own page, with the widest names and every value its rows can have.
        {
            static const char kWide[] = "WWWWWWWWWW WWWWWWWWWWWW WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW W";
            static const char kOneWord[] = "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW";
            std::vector<TypeRow> types;
            std::vector<std::string> codes;
            for (const char* kind = "-LSAHGT"; *kind; ++kind) {
                for (const char* engineKind = "-JTPER"; *engineKind; ++engineKind) {
                    for (const char* weight = "-LMHJ"; *weight; ++weight) {
                        char code[5];
                        std::snprintf(code, sizeof code, "%c%c%c", *kind == '-' ? 'X' : *kind,
                                      *engineKind == '-' ? 'X' : *engineKind, *weight == '-' ? 'X' : *weight);
                        codes.push_back(code);
                    }
                }
            }
            std::sort(codes.begin(), codes.end());
            std::vector<std::string> whats;
            for (const std::string& c : codes) {
                // The engines: none for the first of each kind, eight for the others.
                const char what[5] = {c[0] == 'X' ? '-' : c[0], c[1] == 'X' ? '0' : '8', c[1] == 'X' ? '-' : c[1],
                                      c[2] == 'X' ? '-' : c[2], 0};
                whats.push_back(what);
            }
            for (size_t i = 0; i < codes.size(); ++i) {
                types.push_back({codes[i].c_str(), whats[i].c_str(), i % 3 == 0 ? kWide : i % 3 == 1 ? kOneWord : "W"});
            }
            const std::vector<uint8_t> bytes = aircraftTables(types, {{"WMT", kWide}, {"WWW", kOneWord}});
            AircraftInfo info;
            CHECK(info.open(bytes.data(), bytes.size()));
            ui.setAircraftInfo(&info);
            ui.key(Key::Ok, now += 100);
            while (ui.selected() != 0xB1 && now < 200000) ui.key(Key::Right, now += 100);
            ui.key(Key::Ok, now += 100);
            look("details, with the aircraft's page after them");
            ui.key(Key::Right, now += 100);
            CHECK(ui.screen() == Ui::Screen::Aircraft && ui.selected() == 0xB1);
            const Aircraft* shown = nullptr;
            for (int i = 0; i < t.count(); ++i) {
                if (t.at(i).hex == 0xB1) shown = &t.at(i);
            }
            CHECK(shown != nullptr);
            if (shown) {
                Aircraft a = *shown;
                std::vector<Aircraft> others;
                for (int i = 0; i < t.count(); ++i) {
                    if (t.at(i).hex != 0xB1) others.push_back(t.at(i));
                }
                auto put = [&] {
                    t.beginSnapshot();
                    for (const Aircraft& o : others) t.add(o, 0);
                    t.add(a, 0);
                    t.endSnapshot();
                };
                for (const std::string& c : codes) {
                    std::strcpy(a.type, c.c_str());
                    for (const char* callsign : {"WMT1234W", "WWW1234W", "WWWWWWWW"}) {
                        std::strcpy(a.callsign, callsign);
                        put();
                        char what[40];
                        std::snprintf(what, sizeof what, "aircraft %s of %s", c.c_str(), callsign);
                        look(what);
                    }
                }
                std::strcpy(a.type, "WWWW");  // not in the tables
                a.hex = 0xB1;
                put();
                look("aircraft of a type not known");
                a = *shown;
                put();  // as it was, for what follows
            }
            ui.key(Key::OkLong, now += 100);
            ui.setAircraftInfo(nullptr);
        }

        // The menu, every row chosen in turn, in several states of the settings.
        ui.key(Key::OkLong, now += 100);
        CHECK(ui.screen() == Ui::Screen::Menu);
        struct Variant {
            Filter filter;
            uint8_t volume;
            uint16_t dimAfterSec, sleepSec, offSec;
            bool phoneAlways;
            int32_t cardMb;
            const char* update;
            uint8_t place;
        };
        const Variant variants[] = {
            {Filter::All, 0, 30, 0, 0, false, -1, "", 0},
            {Filter::Airborne, 30, 300, 1200, 1800, true, 31000, "0.10.12-WWWW", Settings::kFollowPhone},
            {Filter::High, 60, 0, 600, 900, false, -2, "", 0},
            {Filter::Low, 100, 120, 0, 300, true, -3, "", 0},
        };
        for (const Variant& v : variants) {
            s.filter = v.filter;
            s.trails = Trails((&v - variants) % int(Trails::Count));
            s.volume = v.volume;
            s.dimAfterSec = v.dimAfterSec;
            s.screenTimeoutSec = v.sleepSec;
            s.offAfterSec = v.offSec;
            s.phoneAlways = v.phoneAlways;
            s.activePlace = v.place;
            st.cardMb = v.cardMb;
            st.updateVersion = v.update;
            for (Units u : {Units::Aviation, Units::Metric, Units::Nautical}) {
                s.units = u;
                for (int row = 0; row < 20; ++row) {  // more than there are: every row comes round
                    look("menu");
                    ui.key(Key::Right, now += 100);
                }
            }
        }
        s.offAfterSec = 0;
        s.activePlace = 0;
        st.updateVersion = "";

        // What the map shows: each thing in the strip, with each of its values.
        ui.key(Key::OkLong, now += 100);  // back to the map...
        ui.key(Key::OkLong, now += 100);  // ...and into the menu from its first row
        ui.key(Key::Right, now += 100);
        ui.key(Key::Right, now += 100);
        ui.key(Key::Ok, now += 100);
        CHECK(ui.screen() == Ui::Screen::Look);
        for (int item = 0; item < 3; ++item) {
            for (int value = 0; value < 4; ++value) {  // as many as the longest list
                look("what the map shows");
                ui.key(Key::Ok, now += 100);
            }
            ui.key(Key::Right, now += 100);
        }
        s.filter = Filter::All;
        s.trails = Trails::Selected;
        s.runways = Runways::Approach;

        // Moving the map, with the arrow each way; then the menu of a moved map.
        ui.key(Key::OkLong, now += 100);  // back to the map...
        ui.key(Key::OkLong, now += 100);  // ...and into the menu from its first row
        ui.key(Key::Right, now += 100);
        ui.key(Key::Ok, now += 100);
        CHECK(ui.screen() == Ui::Screen::Move);
        for (int heading = 0; heading < 8; ++heading) {
            look("moving the map");
            ui.key(Key::Right, now += 100);
        }
        ui.key(Key::Ok, now += 100);
        ui.key(Key::OkLong, now += 100);
        CHECK(ui.moved());
        look("a moved map");
        ui.key(Key::OkLong, now += 100);
        for (int row = 0; row < 3; ++row) {
            look("menu, a moved map");
            ui.key(Key::Right, now += 100);
        }
        for (int row = 0; row < 3; ++row) ui.key(Key::Left, now += 100);
        ui.key(Key::Ok, now += 100);  // back to the place
        CHECK(!ui.moved());
        s.zoom = 2;

        // Info, in each state of what it shows.
        ui.key(Key::OkLong, now += 100);  // back to the map...
        ui.key(Key::OkLong, now += 100);  // ...and into the menu from its first row
        for (int i = 0; i < 12; ++i) ui.key(Key::Right, now += 100);
        ui.key(Key::Ok, now += 100);
        CHECK(ui.screen() == Ui::Screen::Info);
        for (LinkKind link : {LinkKind::Wifi, LinkKind::Phone, LinkKind::None}) {
            st.link = link;
            for (int32_t mb : {31000, -1, -2, -3}) {
                st.cardMb = mb;
                st.phoneConnected = mb > 0;
                st.mapOk = mb != -1;
                st.mapOnCard = mb > 0;
                look("info");
            }
        }
        st.link = LinkKind::Wifi;

        // The card: ready with a file coming in, formatting, unreadable, ejected, missing.
        ui.key(Key::Ok, now += 100);  // back to the menu, on the info row
        ui.key(Key::Right, now += 100);
        ui.key(Key::Ok, now += 100);
        CHECK(ui.screen() == Ui::Screen::Card);
        st.cardMb = 31000;
        st.cardFreeMb = 30000;
        st.cardIncomingPct = 100;
        look("card, ready");
        ui.key(Key::Right, now += 100);
        look("card, the format row");
        ui.key(Key::Ok, now += 100);
        look("card, formatting asked");
        ui.key(Key::Ok, now += 100);
        CHECK(host.formats == 1);
        look("card, formatting");
        now += 2000;
        st.cardIncomingPct = -1;
        // The files of the project's list: what it says of the card's, the row to
        // download, the note when asked, the progress, how it ended.
        st.dataNews = DataNews::Checking;
        look("card, reading the list");
        st.dataNews = DataNews::UpToDate;
        look("card, nothing new");
        st.dataNews = DataNews::NoAnswer;
        look("card, the list did not come");
        st.dataNews = DataNews::New;
        st.dataNewKb = 999 * 1024;  // the widest
        look("card, something new");
        st.dataNewKb = 976;
        look("card, something small new");
        st.dataNewKb = 999 * 1024;
        ui.key(Key::Left, now += 100);  // round to the last row
        look("card, the download row");
        ui.key(Key::Ok, now += 100);
        CHECK(host.dataGets == 1);
        look("card, download asked");
        now += 2000;
        st.cardIncomingPct = 100;
        st.cardIncomingFromWifi = true;
        look("card, a file coming over Wi-Fi");
        st.dataFileNo = st.dataFileCount = 9;
        look("card, one of several files coming over Wi-Fi");
        st.dataFileNo = st.dataFileCount = 0;
        st.cardIncomingPct = -1;
        st.cardIncomingFromWifi = false;
        st.dataNews = DataNews::UpToDate;
        st.dataDownloadsEnded = 1;
        st.dataDownloadOk = true;
        look("card, data updated");
        now += 2000;
        look("card, data updated, after the note");
        st.dataNews = DataNews::New;
        st.dataDownloadsEnded = 2;
        st.dataDownloadOk = false;
        look("card, download failed");
        now += 2000;
        look("card, download failed, after the note");
        for (int32_t mb : {-2, -3, -1}) {
            st.cardMb = mb;
            look("card, not ready");
        }
        ui.key(Key::Ok, now += 100);
        CHECK(host.mounts == 1);
        look("card, looking for it");
        now += 2000;

        // Pairing, and a firmware being installed.
        st.passkey = 999999;
        look("pairing");
        st.passkey = 0;
        st.updatePercent = 100;
        st.updateVersion = "0.10.12";
        look("updating");
        st.updatePercent = -2;
        look("update failed");
        st.updatePercent = -1;
    }
    setLanguage(Language::English);
}

// --------------------------------------------------------------- relief ------

// What the streams of inflate_vectors.h inflate to, by the rules of the script that made them.
static std::vector<uint8_t> vectorText(size_t from, size_t to) {
    static const char kPhrase[] = "the shape of the land, ";
    std::vector<uint8_t> out;
    for (size_t i = from; i < to; ++i) out.push_back(uint8_t(kPhrase[i % (sizeof kPhrase - 1)] ^ ((i / 97) & 3)));
    return out;
}
static std::vector<uint8_t> vectorSkewed() {
    std::vector<uint8_t> out;
    for (int k = 0; k < 12; ++k) out.insert(out.end(), size_t(2048 >> k), uint8_t(k));
    uint32_t r = 2022;
    for (size_t i = out.size() - 1; i > 0; --i) {
        r = r * 1103515245u + 12345u;
        std::swap(out[i], out[(r >> 8) % (i + 1)]);
    }
    return out;
}

static void testInflate() {
    struct Stream {
        const char* name;
        const uint8_t* data;
        size_t len;
        std::vector<uint8_t> plain;
    };
    std::vector<uint8_t> mixed = vectorText(0, 500);
    const std::vector<uint8_t> skewed = vectorSkewed();
    CHECK(skewed.size() == 4095);
    mixed.insert(mixed.end(), skewed.begin(), skewed.begin() + 1500);
    const std::vector<uint8_t> rest = vectorText(500, 900);
    mixed.insert(mixed.end(), rest.begin(), rest.end());
    std::vector<uint8_t> runs;
    for (int k = 0; k < 8; ++k) runs.insert(runs.end(), size_t(20000 + 1111 * k), uint8_t(65 + k % 7));
    const Stream streams[] = {
        {"stored", kDeflatedStored, sizeof kDeflatedStored, vectorText(0, 300)},
        {"fixed", kDeflatedFixed, sizeof kDeflatedFixed, vectorText(0, 600)},
        {"dynamic", kDeflatedDynamic, sizeof kDeflatedDynamic, skewed},
        {"mixed", kDeflatedMixed, sizeof kDeflatedMixed, mixed},
        {"runs", kDeflatedRuns, sizeof kDeflatedRuns, runs},
        {"empty", kDeflatedEmpty, sizeof kDeflatedEmpty, {}},
    };
    Inflater inflater;
    constexpr uint8_t kGuard = 0xA5;
    constexpr size_t kGuards = 16;
    uint32_t r = 7;
    auto next = [&] { return r = r * 1103515245u + 12345u, r >> 8; };
    for (const Stream& st : streams) {
        const size_t size = st.plain.size();
        std::vector<uint8_t> out(size + kGuards, kGuard);
        auto guarded = [&](size_t cap) {  // nothing was written past the room given
            for (size_t i = cap; i < out.size(); ++i) {
                if (out[i] != kGuard) return false;
            }
            return true;
        };
        // Whole: what zlib deflated, and nothing past it.
        const long got = inflater.run(st.data, st.len, out.data(), size);
        if (got != long(size) || !std::equal(st.plain.begin(), st.plain.end(), out.begin())) {
            std::printf("  inflate: the %s stream gave %ld bytes of %zu\n", st.name, got, size);
        }
        CHECK(got == long(size) && std::equal(st.plain.begin(), st.plain.end(), out.begin()));
        CHECK(guarded(size));
        // More room than needed changes nothing; less is an error, and the room is respected.
        CHECK(inflater.run(st.data, st.len, out.data(), size + 8) == long(size));
        if (size > 0) {
            std::fill(out.begin(), out.end(), kGuard);
            CHECK(inflater.run(st.data, st.len, out.data(), size - 1) == -1 && guarded(size - 1));
            std::fill(out.begin(), out.end(), kGuard);
            CHECK(inflater.run(st.data, st.len, out.data(), 0) == -1 && guarded(0));
        }
        // Cut short anywhere: an error, never a result.
        bool cutRefused = true;
        for (size_t len = 0; len < st.len; ++len) {
            if (inflater.run(st.data, len, out.data(), size) != -1) cutRefused = false;
        }
        CHECK(cutRefused);
        CHECK(guarded(size));
        // Damaged: whatever comes out, it stays within the room and the stream.
        std::vector<uint8_t> bad(st.data, st.data + st.len);
        bool stayedIn = true;
        const int rounds = size > 20000 ? 300 : 3000;  // (the long one costs more a round)
        for (int round = 0; round < rounds; ++round) {
            const size_t at = next() % bad.size();
            const uint8_t was = bad[at];
            bad[at] = uint8_t(was ^ (1u << (next() % 8)));
            if (round % 3 == 0) bad[next() % bad.size()] = uint8_t(next());
            const long n = inflater.run(bad.data(), bad.size(), out.data(), size);
            if (n > long(size) || n < -1 || !guarded(size)) stayedIn = false;
            bad.assign(st.data, st.data + st.len);
        }
        CHECK(stayedIn);
        // The object keeps nothing from one stream to the next: the first again.
        CHECK(inflater.run(st.data, st.len, out.data(), size) == long(size));
    }
    // Noise is not a stream; nor is nothing.
    std::vector<uint8_t> noise(600), out(4096 + 16, 0xA5);
    bool stayedIn = true;
    for (int round = 0; round < 2000; ++round) {
        for (uint8_t& b : noise) b = uint8_t(next());
        const long n = inflater.run(noise.data(), 1 + next() % noise.size(), out.data(), 4096);
        if (n > 4096 || n < -1) stayedIn = false;
        for (size_t i = 4096; i < out.size(); ++i) {
            if (out[i] != 0xA5) stayedIn = false;
        }
    }
    CHECK(stayedIn);
    CHECK(inflater.run(noise.data(), 0, out.data(), 4096) == -1);
    const uint8_t reserved[] = {0x07, 0x00};  // a block of the kind the format keeps for later
    CHECK(inflater.run(reserved, sizeof reserved, out.data(), 4096) == -1);
    const uint8_t wrongLength[] = {0x01, 0x02, 0x00, 0xFC, 0xFF, 'a', 'b'};  // a stored block whose two lengths disagree
    CHECK(inflater.run(wrongLength, sizeof wrongLength, out.data(), 4096) == -1);
}

// A relief of the world for the tests, in tiles of ten cells: three plateaus
// on the equator, five degrees wide and ten high, and one across the 180th
// meridian. Everything else is flat and low, and its tiles are left out.
constexpr uint8_t kReliefA = 0x35;     // 60-65 E: height 3, lit (+5)
constexpr uint8_t kReliefB = 0xCA;     // 65-70 E: height 12, in shadow (-6)
constexpr uint8_t kReliefSea = 0x77;   // 40-45 E: where the tests' map has water
constexpr uint8_t kReliefDate = 0x5F;  // 175 E-175 W: height 5, in shadow (-1)
static uint8_t reliefCell(double lat, double lon) {
    if (lat < -5 || lat > 5) return 0;
    if (lon >= 60 && lon < 65) return kReliefA;
    if (lon >= 65 && lon < 70) return kReliefB;
    if (lon >= 40 && lon < 45) return kReliefSea;
    if (lon >= 175 || lon < -175) return kReliefDate;
    return 0;
}
static std::vector<uint8_t> reliefFile(const std::vector<int>& perDegs, int cells = 10) {
    std::vector<uint8_t> f(12 + 16 * perDegs.size(), 0);
    std::memcpy(&f[0], "PRRL", 4);
    put16(&f[4], kReliefFormatVersion);
    put16(&f[6], uint16_t(perDegs.size()));
    put16(&f[8], uint16_t(cells));
    for (size_t level = 0; level < perDegs.size(); ++level) {
        const int perDeg = perDegs[level];
        const uint32_t cols = uint32_t(360 * perDeg / cells), rows = uint32_t(180 * perDeg / cells);
        const size_t index = f.size();
        put16(&f[12 + 16 * level], uint16_t(perDeg));
        put32(&f[12 + 16 * level + 4], cols);
        put32(&f[12 + 16 * level + 8], rows);
        put32(&f[12 + 16 * level + 12], uint32_t(index));
        f.resize(index + size_t(cols) * rows * 6, 0);
        for (uint32_t ty = 0; ty < rows; ++ty) {
            for (uint32_t tx = 0; tx < cols; ++tx) {
                std::vector<uint8_t> tile;
                bool any = false;
                for (int r = 0; r < cells; ++r) {
                    for (int c = 0; c < cells; ++c) {
                        const double lat = 90.0 - (ty * cells + r + 0.5) / perDeg, lon = -180.0 + (tx * cells + c + 0.5) / perDeg;
                        tile.push_back(reliefCell(lat, lon));
                        any = any || tile.back() != 0;
                    }
                }
                if (!any) continue;
                // As one stored block: its length, the same with every bit turned, the cells.
                const size_t entry = index + (size_t(ty) * cols + tx) * 6;
                put32(&f[entry], uint32_t(f.size()));
                put16(&f[entry + 4], uint16_t(tile.size() + 5));
                f.push_back(1);
                f.push_back(uint8_t(tile.size()));
                f.push_back(uint8_t(tile.size() >> 8));
                f.push_back(uint8_t(~tile.size()));
                f.push_back(uint8_t(~tile.size() >> 8));
                f.insert(f.end(), tile.begin(), tile.end());
            }
        }
    }
    return f;
}
// A view with `pxPerDeg` pixels to a degree of latitude, its middle pixel on the middle of a cell.
static View reliefView(double lat, double lon, double pxPerDeg) {
    View v;
    v.center = {lat, lon};
    v.widthKm = float(v.screenW * kKmPerDeg / pxPerDeg);
    return v;
}

static void testRelief() {
    const std::vector<uint8_t> bytes = reliefFile({1, 2, 4});
    MemoryMapSource src(bytes.data(), uint32_t(bytes.size()));
    Relief relief;
    CHECK(!relief.ok());
    std::vector<uint8_t> out(kScreenW * kScreenH, 0xEE);
    CHECK(!relief.sample(reliefView(0, 65, 4), 0, 0, kScreenW, kScreenH, out.data()));  // not open
    CHECK(!relief.open(nullptr));
    CHECK(relief.open(&src) && relief.ok());

    // A pixel to a cell of the finest level: each pixel has its cell's height
    // and shade (0-15, 8 for flat ground), and flat low ground elsewhere.
    View v = reliefView(0.125, 65.125, 4);
    auto at = [&](double lat, double lon) {  // the pixel of a place in the view
        float x, y;
        v.toScreen({lat, lon}, x, y);
        return out[size_t(std::lround(y)) * kScreenW + size_t(std::lround(x))];
    };
    CHECK(relief.sample(v, 0, 0, kScreenW, kScreenH, out.data()));
    CHECK(relief.levelUsed() == 4);
    CHECK(at(0.125, 62.625) == 0x3D && at(3.125, 61.125) == 0x3D && at(-3.875, 63.875) == 0x3D);
    CHECK(at(0.125, 67.625) == 0xC2 && at(3.125, 68.875) == 0xC2);
    CHECK(at(0.125, 75.125) == 0x08 && at(8.125, 62.625) == 0x08 && at(-8.125, 67.625) == 0x08);
    // Between two cells, between their values: from one plateau to the next.
    {
        float x, y;
        v.toScreen({0.125, 65.0}, x, y);
        const int row = int(std::lround(y)), col = int(std::lround(x));
        bool between = true;
        for (int dx = -3; dx <= 3; ++dx) {
            const uint8_t here = out[size_t(row) * kScreenW + size_t(col + dx)];
            const uint8_t before = out[size_t(row) * kScreenW + size_t(col + dx - 1)];
            if ((here >> 4) < (before >> 4) || (here & 15) > (before & 15)) between = false;  // higher and darker, eastwards
            if ((here >> 4) < 3 || (here >> 4) > 12 || (here & 15) < 2 || (here & 15) > 13) between = false;
        }
        CHECK(between);
    }
    // A part of the screen only: the same values, from that corner.
    {
        std::vector<uint8_t> part(40 * 30, 0xEE);
        CHECK(relief.sample(v, 20, 70, 40, 30, part.data()));
        bool same = true;
        for (int y = 0; y < 30; ++y) {
            for (int x = 0; x < 40; ++x) {
                if (part[size_t(y) * 40 + size_t(x)] != out[size_t(70 + y) * kScreenW + size_t(20 + x)]) same = false;
            }
        }
        CHECK(same);
        CHECK(!relief.sample(v, 0, 0, 0, 10, part.data()) && !relief.sample(v, 0, 0, 10, -1, part.data()));
    }

    // Closer than the finest level: the same land, larger, and smooth between its cells.
    v = reliefView(0.125, 65.125, 16);
    CHECK(relief.sample(v, 0, 0, kScreenW, kScreenH, out.data()) && relief.levelUsed() == 4);
    CHECK(at(0.125, 63.0) == 0x3D && at(0.125, 67.0) == 0xC2);
    {
        float x, y;
        v.toScreen({0.125, 65.0}, x, y);
        const uint8_t mid = out[size_t(std::lround(y)) * kScreenW + size_t(std::lround(x))];
        CHECK((mid >> 4) > 3 && (mid >> 4) < 12 && (mid & 15) > 2 && (mid & 15) < 13);
    }
    // Wider views take the coarser levels: a cell is never much more than a pixel and a half.
    v = reliefView(0.25, 65.25, 2);
    CHECK(relief.sample(v, 0, 0, kScreenW, kScreenH, out.data()) && relief.levelUsed() == 2);
    CHECK(at(0.25, 62.75) == 0x3D && at(0.25, 67.75) == 0xC2 && at(0.25, 80.25) == 0x08);
    v = reliefView(0.5, 65.5, 1);
    CHECK(relief.sample(v, 0, 0, kScreenW, kScreenH, out.data()) && relief.levelUsed() == 1);
    CHECK(at(0.5, 62.5) == 0x3D && at(4, 66.5) == 0xC2 && at(0.5, 42.5) == 0x7F && at(0.5, 100.5) == 0x08);
    v = reliefView(0.5, 65.5, 1.5);  // the coarsest would do here too
    CHECK(relief.sample(v, 0, 0, kScreenW, kScreenH, out.data()) && relief.levelUsed() == 1);
    v = reliefView(0.5, 65.5, 1.7);
    CHECK(relief.sample(v, 0, 0, kScreenW, kScreenH, out.data()) && relief.levelUsed() == 2);
    v = reliefView(0.5, 65.5, 0.9);  // wider than the coarsest level was made for: that one all the same
    CHECK(relief.sample(v, 0, 0, kScreenW, kScreenH, out.data()) && relief.levelUsed() == 1);
    CHECK(at(0.5, 62.5) == 0x3D && at(0.5, 100.5) == 0x08);
    v = reliefView(0.5, 65.5, 0.2);  // ... until its cells are too many for a view: nothing, rather than too much
    CHECK(!relief.sample(v, 0, 0, kScreenW, kScreenH, out.data()));

    // Across the 180th meridian the land goes on.
    v = reliefView(0.125, 179.875, 4);
    CHECK(relief.sample(v, 0, 0, kScreenW, kScreenH, out.data()));
    CHECK(at(0.125, 177.125) == 0x57 && at(0.125, -177.125) == 0x57 && at(0.125, 179.875) == 0x57);
    CHECK(at(0.125, 172.125) == 0x08 && at(0.125, -172.125) == 0x08);
    v = reliefView(0.125, -179.875, 4);
    CHECK(relief.sample(v, 0, 0, kScreenW, kScreenH, out.data()));
    CHECK(at(0.125, 177.125) == 0x57 && at(0.125, -177.125) == 0x57);

    // Far north the meridians crowd together, and a view is the whole way
    // round the world: a coarser level, whose cells fit the room.
    v = reliefView(84.9, 10, 4);
    const uint32_t tilesBefore = relief.tilesRead();
    CHECK(relief.sample(v, 0, 0, kScreenW, kScreenH, out.data()) && relief.levelUsed() < 4);
    CHECK(relief.tilesRead() == tilesBefore);  // nothing but flat ground up there
    bool flat = true;
    for (uint8_t b : out) flat = flat && b == 0x08;
    CHECK(flat);
    v = reliefView(-84.9, 10, 4);
    CHECK(relief.sample(v, 0, 0, kScreenW, kScreenH, out.data()));
    {
        // With the fine level alone there is no such way out: nothing, rather than too much.
        const std::vector<uint8_t> fine = reliefFile({4});
        MemoryMapSource fineSrc(fine.data(), uint32_t(fine.size()));
        Relief only;
        CHECK(only.open(&fineSrc));
        CHECK(!only.sample(reliefView(84.9, 10, 4), 0, 0, kScreenW, kScreenH, out.data()));
        CHECK(only.sample(reliefView(0.125, 65.125, 4), 0, 0, kScreenW, kScreenH, out.data()));
        CHECK(only.sample(reliefView(0.5, 65.5, 3), 0, 0, kScreenW, kScreenH, out.data()) && only.levelUsed() == 4);
        CHECK(!only.sample(reliefView(0.5, 65.5, 1), 0, 0, kScreenW, kScreenH, out.data()));
    }

    // Tiles are read when a view needs them, and only those with something in them.
    v = reliefView(0.125, 65.125, 4);
    const uint32_t before = relief.tilesRead();
    CHECK(relief.sample(v, 0, 0, kScreenW, kScreenH, out.data()));
    CHECK(relief.tilesRead() - before == 16);  // 60-70 E by 5 S-5 N, in tiles of two and a half degrees
    relief.close();
    CHECK(!relief.ok() && !relief.sample(v, 0, 0, kScreenW, kScreenH, out.data()));

    // Files that are not a relief this code reads.
    auto opens = [&](const std::function<void(std::vector<uint8_t>&)>& change) {
        std::vector<uint8_t> odd = reliefFile({1, 2});
        change(odd);
        MemoryMapSource oddSrc(odd.data(), uint32_t(odd.size()));
        Relief r;
        return r.open(&oddSrc);
    };
    CHECK(opens([](std::vector<uint8_t>&) {}));
    CHECK(!opens([](std::vector<uint8_t>& f) { f[0] = 'X'; }));
    CHECK(!opens([](std::vector<uint8_t>& f) { put16(&f[4], kReliefFormatVersion + 1); }));
    CHECK(!opens([](std::vector<uint8_t>& f) { put16(&f[6], 0); }));
    CHECK(!opens([](std::vector<uint8_t>& f) { put16(&f[6], 7); }));
    CHECK(!opens([](std::vector<uint8_t>& f) { put16(&f[8], 4); }));     // tiles too small to be worth an index
    CHECK(!opens([](std::vector<uint8_t>& f) { put16(&f[8], 200); }));   // or too large to inflate at a time
    CHECK(!opens([](std::vector<uint8_t>& f) { put16(&f[12], 0); }));
    CHECK(!opens([](std::vector<uint8_t>& f) { put32(&f[12 + 4], 35); }));   // not the whole way round
    CHECK(!opens([](std::vector<uint8_t>& f) { put32(&f[12 + 8], 19); }));   // nor from pole to pole
    CHECK(!opens([](std::vector<uint8_t>& f) { put32(&f[12 + 16 + 12], uint32_t(f.size()) - 100); }));  // an index past the end
    CHECK(!opens([](std::vector<uint8_t>& f) { f.resize(20); }));
    CHECK(!opens([](std::vector<uint8_t>& f) { f.resize(8); }));
    {
        // Levels must go from the coarsest to the finest.
        std::vector<uint8_t> swapped = reliefFile({2, 1});
        MemoryMapSource swappedSrc(swapped.data(), uint32_t(swapped.size()));
        Relief r;
        CHECK(!r.open(&swappedSrc));
    }

    // A file damaged after its header: the views that meet the damage get
    // nothing, the others their land.
    {
        std::vector<uint8_t> odd = reliefFile({4});
        const uint32_t cols = 360 * 4 / 10;
        auto entryOf = [&](double lat, double lon) {
            const uint32_t ty = uint32_t((90.0 - lat) * 4 / 10), tx = uint32_t((lon + 180.0) * 4 / 10);
            return size_t(12 + 16) + (size_t(ty) * cols + tx) * 6;
        };
        const size_t tileA = entryOf(1, 61);
        const uint32_t where = get32(&odd[tileA]);
        CHECK(where != 0 && get16(&odd[tileA + 4]) == 105);
        odd[where + 1] ^= 0x10;  // the stored block's length no longer agrees with itself
        MemoryMapSource oddSrc(odd.data(), uint32_t(odd.size()));
        Relief r;
        CHECK(r.open(&oddSrc));
        CHECK(!r.sample(reliefView(0.125, 65.125, 4), 0, 0, kScreenW, kScreenH, out.data()));
        CHECK(r.sample(reliefView(0.125, 179.875, 4), 0, 0, kScreenW, kScreenH, out.data()));
        odd[where + 1] ^= 0x10;
        CHECK(r.sample(reliefView(0.125, 65.125, 4), 0, 0, kScreenW, kScreenH, out.data()));
        put16(&odd[tileA + 4], 60);  // cut short
        CHECK(!r.sample(reliefView(0.125, 65.125, 4), 0, 0, kScreenW, kScreenH, out.data()));
        put16(&odd[tileA + 4], 105);
        put32(&odd[tileA], uint32_t(odd.size()) - 50);  // past the end of the file
        CHECK(!r.sample(reliefView(0.125, 65.125, 4), 0, 0, kScreenW, kScreenH, out.data()));
    }
}

// The land of the map lit by the relief, and what the interface does with it:
// a fourth thing under "what the map shows", there only with a relief.
static void testReliefOnMap() {
    const std::vector<uint8_t> mapBytes = tinyMap();  // land from 45 to 135 E, 45 S to 45 N
    MemoryMapSource mapSrc(mapBytes.data(), uint32_t(mapBytes.size()));
    Basemap map;
    CHECK(map.open(&mapSrc));
    const std::vector<uint8_t> reliefBytes = reliefFile({1, 2, 4});
    MemoryMapSource reliefSrc(reliefBytes.data(), uint32_t(reliefBytes.size()));
    Relief relief;
    CHECK(relief.open(&reliefSrc));

    std::vector<Color> px(kScreenW * kScreenH, 0);
    Canvas c(px.data(), kScreenW, kScreenH);
    View v = reliefView(0.125, 55.125, 4);  // the coast on the left, the two plateaus on the right
    auto at = [&](double lat, double lon) {
        float x, y;
        v.toScreen({lat, lon}, x, y);
        return px[size_t(std::lround(y)) * kScreenW + size_t(std::lround(x))];
    };
    auto light = [](Color col) { return int(col >> 11) * 2 + int((col >> 5) & 63) + int(col & 31) * 2; };
    MapStyle style;
    style.showUrban = false;

    // No relief, or none asked for: the land of one colour.
    style.shadeLand = true;
    CHECK(!map.hasRelief());
    map.render(c, v, style);
    CHECK(at(0.125, 62.625) == style.land && at(0.125, 67.625) == style.land && at(0.125, 42.625) == style.water);
    map.setRelief(&relief);
    CHECK(map.hasRelief());
    style.shadeLand = false;
    map.render(c, v, style);
    CHECK(at(0.125, 62.625) == style.land && at(0.125, 67.625) == style.land);

    // Shaded: lit slopes lighter, those in shadow darker, flat ground and water as they were.
    style.shadeLand = true;
    map.render(c, v, style);
    const Color litLand = at(0.125, 62.625), darkLand = at(0.125, 67.625);
    CHECK(light(litLand) > light(style.land) && light(darkLand) < light(style.land));
    CHECK(at(0.125, 50.125) == style.land && at(10.125, 62.625) == style.land);
    CHECK(at(0.125, 42.625) == style.water);  // the sea has slopes in this file, and stays the sea
    // Tinted: the same, and the higher the ground the lighter.
    style.tintLand = true;
    map.render(c, v, style);
    CHECK(light(at(0.125, 62.625)) > light(litLand) && light(at(0.125, 67.625)) > light(darkLand));
    CHECK(light(at(0.125, 67.625)) - light(darkLand) > light(at(0.125, 62.625)) - light(litLand));  // B is the higher
    CHECK(at(0.125, 50.125) == style.land && at(0.125, 42.625) == style.water);
    style.tintLand = false;
    // Only inside the part of the canvas being drawn.
    std::fill(px.begin(), px.end(), Color(0x1234));
    c.setClip(0, 40, kScreenW, 60);
    map.render(c, v, style);
    c.resetClip();
    CHECK(px[0] == 0x1234 && px[size_t(39) * kScreenW + 100] == 0x1234 && px[size_t(100) * kScreenW + 100] == 0x1234);
    CHECK(at(0.125, 62.625) == litLand);
    // The relief goes (its card was taken out): the plain land again.
    relief.close();
    CHECK(!map.hasRelief());
    map.render(c, v, style);
    CHECK(at(0.125, 62.625) == style.land);
    CHECK(relief.open(&reliefSrc));

    // The interface: the map's picture follows the setting, which starts shaded.
    Settings s;
    s.setDefaults();
    s.places[0].pos = {5.0, 65.0};  // 600 km across: the two plateaus below the middle, flat land above
    s.zoom = 0;
    Traffic t;
    RouteCache routes;
    RecordingHost host;
    Ui ui(s, t, routes, &map, host);
    Status st;
    st.link = LinkKind::Wifi;
    st.hasData = true;
    uint32_t now = 1000;
    std::vector<TextBox> texts;
    c.traceText(&texts);
    auto shows = [&](const char* what) {
        texts.clear();
        ui.render(c, st, now += 100);
        for (const TextBox& b : texts) {
            if (b.text == what) return true;
        }
        return false;
    };
    auto has = [&](const char* what) {
        for (const TextBox& b : texts) {
            if (b.text == what) return true;
        }
        return false;
    };
    CHECK(s.relief == ReliefStyle::Shaded);
    ui.render(c, st, now += 100);
    v = ui.view();
    const Color flatLand = at(7, 66.5);
    CHECK(flatLand == MapStyle().land);
    const Color shaded = at(4, 66.5);
    CHECK(light(shaded) < light(flatLand) && light(at(4, 63.5)) > light(flatLand));
    CHECK(relief.levelUsed() == 4);  // the finest this file has: its cells are larger than a pixel all the same

    // "What the map shows" has the relief as its last thing.
    ui.key(Key::OkLong, now += 100);
    ui.key(Key::Right, now += 100);
    ui.key(Key::Right, now += 100);
    ui.key(Key::Ok, now += 100);
    CHECK(ui.screen() == Ui::Screen::Look);
    ui.key(Key::Left, now += 100);  // back from the first: the last
    CHECK(shows("RELIEF") && has("SHADED"));
    const int saves = host.saves;
    ui.key(Key::Ok, now += 100);
    CHECK(s.relief == ReliefStyle::Tinted && host.saves == saves + 1);
    CHECK(shows("RELIEF") && has("TINTED"));
    CHECK(light(at(4, 66.5)) > light(shaded));
    ui.key(Key::Ok, now += 100);
    CHECK(s.relief == ReliefStyle::Off && shows("RELIEF") && has("OFF"));
    CHECK(at(4, 66.5) == flatLand);
    ui.key(Key::Ok, now += 100);
    CHECK(s.relief == ReliefStyle::Shaded && shows("SHADED") && at(4, 66.5) == shaded);
    ui.key(Key::Right, now += 100);  // round to the first
    CHECK(shows("FILTER") && !has("RELIEF"));
    ui.key(Key::Left, now += 100);
    // Every word of it fits, in each language.
    for (uint8_t language = 0; language < uint8_t(Language::Count); ++language) {
        s.language = Language(language);
        for (int value = 0; value < int(ReliefStyle::Count); ++value) {
            texts.clear();
            ui.render(c, st, now += 100);
            char where[60];
            std::snprintf(where, sizeof where, "%s, the relief in the map's strip", languageName(Language(language)));
            CHECK(textsClear(texts, where));
            ui.key(Key::Ok, now += 100);
        }
    }
    s.language = Language::Italian;
    CHECK(shows("RILIEVO") && has("OMBRE"));
    ui.key(Key::Ok, now += 100);
    CHECK(shows("TINTE"));
    ui.key(Key::Ok, now += 100);
    CHECK(shows("RILIEVO") && has("NO"));
    ui.key(Key::Ok, now += 100);
    s.language = Language::English;

    // The relief goes while its thing is the one shown: the first thing, the plain land.
    CHECK(shows("RELIEF"));
    relief.close();
    CHECK(shows("FILTER") && !has("RELIEF"));
    CHECK(at(4, 66.5) == flatLand);
    const Filter filter = s.filter;
    ui.key(Key::Ok, now += 100);  // changes what the strip shows, not the setting that is no longer there
    CHECK(s.filter != filter && s.relief == ReliefStyle::Shaded);
    ui.key(Key::Right, now += 100);
    ui.key(Key::Right, now += 100);
    CHECK(shows("RUNWAYS"));
    ui.key(Key::Right, now += 100);  // three things only, without a relief
    CHECK(shows("FILTER"));
    // It comes back (the card too): shaded again, by the setting kept all along.
    CHECK(relief.open(&reliefSrc));
    CHECK(shows("FILTER") && at(4, 66.5) == shaded);
    ui.key(Key::Left, now += 100);
    CHECK(shows("RELIEF") && has("SHADED"));
    c.traceText(nullptr);
}

// ----------------------------------------------------------------- gzip ------

static void testGzip() {
    // "hello" in a stored deflate block (final, type 0, its length and the
    // complement), then the trailer: the CRC-32 of "hello" and 5 bytes.
    const uint8_t deflated[] = {0x01, 0x05, 0x00, 0xfa, 0xff, 'h', 'e', 'l', 'l', 'o'};
    const uint8_t trailer[] = {0x86, 0xa6, 0x10, 0x36, 5, 0, 0, 0};
    auto member = [&](std::vector<uint8_t> v) {
        v.insert(v.end(), deflated, deflated + sizeof deflated);
        v.insert(v.end(), trailer, trailer + sizeof trailer);
        return v;
    };
    const std::vector<uint8_t> plain = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 3};
    GzipMember m;
    std::vector<uint8_t> v = member(plain);
    CHECK(gzipMember(v.data(), v.size(), m));
    CHECK(m.deflated == v.data() + plain.size() && m.deflatedLen == sizeof deflated);
    CHECK(m.crc == 0x3610a686u && m.size == 5);

    // Every optional field: three extra bytes, a name, a comment, the header's checksum.
    const std::vector<uint8_t> every = {0x1f, 0x8b, 8, 2 | 4 | 8 | 16, 0, 0, 0, 0, 0, 3, 3,   0,   'a',  'b',
                                        'c',  'x',  '.', 'j', 's', 'o', 'n', 0, 'h', 'i', 0, 0x56, 0x58};
    v = member(every);
    CHECK(gzipMember(v.data(), v.size(), m));
    CHECK(m.deflated == v.data() + every.size() && m.deflatedLen == sizeof deflated && m.size == 5);

    // Not gzip, another method, a newer format, too short to be anything.
    for (int which = 1; which <= 3; ++which) {
        v = member(plain);
        v[size_t(which)] = which == 1 ? 0x8c : which == 2 ? 7 : 0x20;
        CHECK(!gzipMember(v.data(), v.size(), m));
    }
    v = member(plain);
    CHECK(!gzipMember(v.data(), 17, m));
    // A header and a trailer with nothing between them.
    v = plain;
    v.insert(v.end(), trailer, trailer + sizeof trailer);
    CHECK(!gzipMember(v.data(), v.size(), m));
    // Fields that would run into the trailer: a name without its zero, 255
    // extra bytes announced and 10 there.
    v = {0x1f, 0x8b, 8, 8, 0, 0, 0, 0, 0, 3, 'x'};
    v.insert(v.end(), trailer, trailer + sizeof trailer);
    CHECK(!gzipMember(v.data(), v.size(), m));
    v = member({0x1f, 0x8b, 8, 4, 0, 0, 0, 0, 0, 3, 0xff, 0x00});
    CHECK(!gzipMember(v.data(), v.size(), m));
}

// ---------------------------------------------------------- route alerts ------

static Route knownRoute(const char* callsign, const char* from, LatLon fromPos, const char* to, LatLon toPos) {
    Route r;
    std::snprintf(r.callsign, sizeof r.callsign, "%s", callsign);
    std::snprintf(r.from, sizeof r.from, "%s", from);
    std::snprintf(r.to, sizeof r.to, "%s", to);
    r.fromPos = fromPos;
    r.toPos = toPos;
    r.hasAirports = true;
    r.state = Route::State::Known;
    return r;
}

struct AskLog {
    std::vector<std::string> callsigns;
    static void ask(void* ctx, const char* cs) { static_cast<AskLog*>(ctx)->callsigns.push_back(cs); }
};

struct AlertHost : Host {
    std::vector<std::string> alertRoutes;
    std::string route;
    int backlight = -1;
    int powerOffs = 0;
    void requestAlertRoute(const char* cs) override { alertRoutes.push_back(cs); }
    void powerOff() override { ++powerOffs; }
    void requestRoute(const char* cs) override { route = cs; }
    void setBacklight(uint8_t pct) override { backlight = pct; }
};

static void testRouteAlerts() {
    const LatLon cta{37.4668, 15.0664}, fco{41.8003, 12.2389}, pmo{38.1759, 13.0910}, lin{45.4451, 9.2767};

    // A new device: on, with the flights of Catania.
    RouteAlerts a;
    a.setDefaults();
    CHECK(a.enabled && a.active() && a.count == 1);
    CHECK(a.rules[0].kind == RouteRule::Kind::City && !std::strcmp(a.rules[0].from, "CTA"));
    CHECK(!std::strcmp(a.rules[0].label, "BZZ") && a.rules[0].icon == AlertIcon::Fly);

    // City: from or to it. Route: that direction only.
    const LatLon nearCta{37.50, 15.05};
    const Route ctaFco = knownRoute("AZA1", "CTA", cta, "FCO", fco);
    const Route fcoCta = knownRoute("AZA2", "FCO", fco, "CTA", cta);
    const Route pmoLin = knownRoute("AZA3", "PMO", pmo, "LIN", lin);
    CHECK(ruleMatches(a.rules[0], ctaFco, nearCta));
    CHECK(ruleMatches(a.rules[0], fcoCta, nearCta));
    CHECK(!ruleMatches(a.rules[0], pmoLin, {38.2, 13.1}));
    RouteRule route;
    route.kind = RouteRule::Kind::Route;
    std::strcpy(route.from, "CTA");
    std::strcpy(route.to, "FCO");
    CHECK(ruleMatches(route, ctaFco, nearCta));
    CHECK(!ruleMatches(route, fcoCta, nearCta));
    // An old route in the database: the aircraft cannot be flying it.
    CHECK(!ruleMatches(a.rules[0], ctaFco, {52.3, 4.8}));
    // Without the airports' positions there is no telling: not announced.
    Route noPos = ctaFco;
    noPos.hasAirports = false;
    CHECK(!ruleMatches(a.rules[0], noPos, nearCta));
    Route unknown = ctaFco;
    unknown.state = Route::State::NotFound;
    CHECK(!ruleMatches(a.rules[0], unknown, nearCta));

    // Rules are made legal: codes in capitals, a label of 8 characters at
    // most (UTF-8 ones counted as one), no rule without its airports.
    {
        RouteAlerts b;
        b.count = 4;
        std::strcpy(b.rules[0].from, "cta");
        std::strcpy(b.rules[0].to, "XYZ");  // a city rule has no second airport
        std::strcpy(b.rules[0].label, "\xC3\x80\xC3\x88\xC3\x89\xC3\x8C\xC3\x92\xC3\x99" "ABC");  // 9 characters, 15 bytes
        b.rules[1].kind = RouteRule::Kind::Route;
        std::strcpy(b.rules[1].from, "PMO");  // a route without its arrival
        std::strcpy(b.rules[2].from, "C-A");  // not a code
        b.rules[3].kind = RouteRule::Kind(9);
        b.rules[3].icon = AlertIcon(42);
        std::strcpy(b.rules[3].from, "fco");
        std::strcpy(b.rules[3].label, "ABCDEFGHIJ");
        b.sanitize();
        CHECK(b.count == 2);
        CHECK(!std::strcmp(b.rules[0].from, "CTA") && !b.rules[0].to[0]);
        CHECK(!std::strcmp(b.rules[0].label, "\xC3\x80\xC3\x88\xC3\x89\xC3\x8C\xC3\x92\xC3\x99" "AB"));
        CHECK(b.rules[1].kind == RouteRule::Kind::City && b.rules[1].icon == AlertIcon::Fly);
        CHECK(!std::strcmp(b.rules[1].from, "FCO") && !std::strcmp(b.rules[1].label, "ABCDEFGH"));
    }

    // The message: what goes is what comes back; a short one keeps the rules it holds.
    {
        RouteAlerts b;
        b.setDefaults();
        b.enabled = false;
        b.count = 2;
        b.rules[1] = route;
        b.rules[1].icon = AlertIcon::Heart;
        std::strcpy(b.rules[1].label, "ROMA");
        uint8_t buf[proto::kRouteAlertsMsgMax];
        const size_t n = proto::encodeRouteAlertsMsg(proto::Msg::RouteAlerts, b, buf);
        CHECK(n == 1 + 2 + 2 * kRouteRuleBytes);
        RouteAlerts c;
        CHECK(proto::decodeRouteAlertsMsg(buf, n, proto::Msg::RouteAlerts, c));
        CHECK(!c.enabled && c.count == 2 && c.rules[1].kind == RouteRule::Kind::Route);
        CHECK(!std::strcmp(c.rules[1].to, "FCO") && c.rules[1].icon == AlertIcon::Heart && !std::strcmp(c.rules[1].label, "ROMA"));
        CHECK(!proto::decodeRouteAlertsMsg(buf, n, proto::Msg::RouteAlertsSet, c));  // another type
        RouteAlerts d;
        CHECK(proto::decodeRouteAlertsMsg(buf, n - 1, proto::Msg::RouteAlerts, d) && d.count == 1);
        CHECK(!proto::decodeRouteAlertsMsg(buf, 2, proto::Msg::RouteAlerts, d) && d.count == 1);  // left as it was
        buf[2] = 0;  // no rules: the alerts are off in practice
        CHECK(proto::decodeRouteAlertsMsg(buf, 3, proto::Msg::RouteAlerts, d) && d.count == 0 && !d.active());
    }

    // The lookups: one every 5 s at most, none while the service rests after a 429.
    {
        RouteLookupPace pace;
        CHECK(pace.mayAsk(1000));
        pace.asked(1000);
        CHECK(!pace.mayAsk(5999) && pace.mayAsk(6000));
        pace.tooMany(120, 6000);
        CHECK(!pace.mayAsk(60000) && pace.restingSec(6000) == 120 && pace.mayAsk(126000));
        CHECK(pace.due(60000));  // the phone does not rest: only the time between questions counts
        pace.tooMany(0, 200000);  // it did not say: a quarter of an hour
        CHECK(pace.restingSec(200000) == 15 * 60 && !pace.mayAsk(200000 + 899000) && pace.mayAsk(200000 + 900000));
    }

    // Watching: routes asked for the aircraft in flight within 10 km, nearest first.
    {
        Traffic t;
        RouteCache routes;
        RouteAlertWatch w;
        AskLog log;
        auto snapshot = [&](std::vector<Aircraft> list) {
            t.beginSnapshot();
            for (const Aircraft& x : list) t.add(x, 0);
            t.endSnapshot();
        };
        Aircraft near1 = plane(0xB1, cta.lat + 0.02, cta.lon, 200, 0);  // about 2 km
        std::strcpy(near1.callsign, "AZA1");
        Aircraft near2 = plane(0xB2, cta.lat + 0.06, cta.lon, 200, 0);  // about 7 km
        std::strcpy(near2.callsign, "AZA2");
        Aircraft far = plane(0xB3, cta.lat + 0.2, cta.lon, 200, 0);  // about 22 km
        std::strcpy(far.callsign, "AZA9");
        Aircraft ground = plane(0xB4, cta.lat, cta.lon + 0.01, 0, 0);
        ground.onGround = true;
        std::strcpy(ground.callsign, "AZA8");
        Aircraft noName = plane(0xB5, cta.lat, cta.lon - 0.01, 200, 0);
        uint32_t now = 1000;
        snapshot({near2, far, ground, noName, near1});
        CHECK(!w.look(a, t, routes, cta, RouteAlertWatch::kRadiusKm, now, AskLog::ask, &log));
        CHECK(log.callsigns == std::vector<std::string>({"AZA1", "AZA2"}));
        // Not again at every snapshot; again after a minute without an answer.
        CHECK(!w.look(a, t, routes, cta, RouteAlertWatch::kRadiusKm, now += 8000, AskLog::ask, &log) && log.callsigns.size() == 2);
        // A flight being looked up for its page is not asked for twice.
        routes.markPending("AZA2", now);
        CHECK(!w.look(a, t, routes, cta, RouteAlertWatch::kRadiusKm, now += 60000, AskLog::ask, &log));
        CHECK(log.callsigns.size() == 3 && log.callsigns[2] == "AZA1");

        // The routes come: the flight of Catania is announced, the other is not.
        routes.put(knownRoute("AZA1", "CTA", cta, "FCO", fco));
        routes.put(knownRoute("AZA2", "PMO", pmo, "LIN", lin));
        CHECK(w.look(a, t, routes, cta, RouteAlertWatch::kRadiusKm, now += 8000, AskLog::ask, &log));
        CHECK(w.hasNote() && w.waiting() == 1 && !std::strcmp(w.note().label, "BZZ") && w.note().icon == AlertIcon::Fly);
        // Once per passage.
        CHECK(!w.look(a, t, routes, cta, RouteAlertWatch::kRadiusKm, now += 8000, AskLog::ask, &log) && w.waiting() == 1);
        // Out of the radius for less than ten minutes, then back: still the same passage.
        snapshot({near2});
        CHECK(!w.look(a, t, routes, cta, RouteAlertWatch::kRadiusKm, now += 9 * 60000, AskLog::ask, &log));
        snapshot({near1, near2});
        CHECK(!w.look(a, t, routes, cta, RouteAlertWatch::kRadiusKm, now += 8000, AskLog::ask, &log) && w.waiting() == 1);
        // Counted from the last time it was seen inside: back a moment before
        // ten minutes, still the same passage; out for ten minutes, a new one.
        const uint32_t inside = now;
        snapshot({near2});
        CHECK(!w.look(a, t, routes, cta, RouteAlertWatch::kRadiusKm, now += 8000, AskLog::ask, &log));
        snapshot({near1, near2});
        CHECK(!w.look(a, t, routes, cta, RouteAlertWatch::kRadiusKm, now = inside + 10 * 60000 - 1, AskLog::ask, &log) && w.waiting() == 1);
        snapshot({near2});
        CHECK(!w.look(a, t, routes, cta, RouteAlertWatch::kRadiusKm, now += 10 * 60000, AskLog::ask, &log));
        snapshot({near1, near2});
        CHECK(w.look(a, t, routes, cta, RouteAlertWatch::kRadiusKm, now += 8000, AskLog::ask, &log) && w.waiting() == 2);
        // Notes wait in a row; each press takes one away.
        w.dismiss();
        CHECK(w.waiting() == 1 && !std::strcmp(w.note().label, "BZZ"));
        w.dismiss();
        CHECK(!w.hasNote());

        // Two rules, two aircraft announced together: two notes, the nearest first.
        RouteAlerts two = a;
        two.count = 2;
        two.rules[1].kind = RouteRule::Kind::Route;
        std::strcpy(two.rules[1].from, "PMO");
        std::strcpy(two.rules[1].to, "LIN");
        two.rules[1].icon = AlertIcon::Star;
        std::strcpy(two.rules[1].label, "MILANO");
        RouteAlertWatch w2;
        CHECK(w2.look(two, t, routes, {cta.lat + 0.03, cta.lon}, RouteAlertWatch::kRadiusKm, now += 1000, AskLog::ask, &log));
        CHECK(w2.waiting() == 2);
        w2.dismiss();
        CHECK(w2.waiting() == 1 && !std::strcmp(w2.note().label, "MILANO") && w2.note().icon == AlertIcon::Star);

        // Switched off: nothing is asked, nothing announced.
        RouteAlerts off = a;
        off.enabled = false;
        RouteAlertWatch w3;
        const size_t asked = log.callsigns.size();
        CHECK(!w3.look(off, t, routes, cta, RouteAlertWatch::kRadiusKm, now += 1000, AskLog::ask, &log) && !w3.hasNote());
        CHECK(log.callsigns.size() == asked);

        // The circle is the caller's: 12 km is outside 10 km, inside 15 (the display asleep).
        Aircraft at12 = plane(0xB7, cta.lat + 0.11, cta.lon, 200, 0);
        std::strcpy(at12.callsign, "AZA4");
        routes.put(knownRoute("AZA4", "CTA", cta, "FCO", fco));
        Traffic t12;
        t12.beginSnapshot();
        t12.add(at12, 0);
        t12.endSnapshot();
        RouteAlertWatch w4;
        CHECK(!w4.look(a, t12, routes, cta, RouteAlertWatch::kRadiusKm, now += 1000, AskLog::ask, &log) && !w4.hasNote());
        CHECK(w4.look(a, t12, routes, cta, RouteAlertWatch::kRadiusAsleepKm, now += 1000, AskLog::ask, &log));
        CHECK(!std::strcmp(w4.note().label, "BZZ"));
    }

    // In the interface: the data covers 10 km around the user at any zoom.
    {
        Settings s;
        s.setDefaults();
        s.places[0].pos = cta;
        s.zoom = kZoomCount - 1;  // the closest view: a few km across
        Traffic t;
        RouteCache routes;
        AlertHost host;
        Ui ui(s, t, routes, nullptr, host);
        const float screenOnly = ui.queryRadiusKm();
        CHECK(screenOnly < 10);
        RouteAlerts rules;
        rules.setDefaults();
        ui.setRouteAlerts(&rules);
        CHECK_NEAR(ui.queryRadiusKm(), 10, 1e-3);
        rules.enabled = false;
        CHECK(ui.queryRadiusKm() == screenOnly);
        rules.enabled = true;

        std::vector<Color> px(kScreenW * kScreenH, 0);
        Canvas fb(px.data(), kScreenW, kScreenH);
        Status st;
        st.link = LinkKind::Wifi;
        st.hasData = true;
        st.version = "test";
        uint32_t now = 1000;

        // A phone connected that said where it is, but the map is on a place:
        // the alerts look from the middle of the map.
        st.phoneConnected = true;
        ui.render(fb, st, now);
        const LatLon phone{cta.lat + 0.5, cta.lon};  // about 56 km north of the map's middle
        ui.setPhoneLocation(phone);
        CHECK_NEAR(ui.queryRadiusKm(), 10, 1e-3);

        Aircraft byPhone = plane(0xC1, phone.lat + 0.02, phone.lon, 200, 0);
        std::strcpy(byPhone.callsign, "AZA5");
        Aircraft byMap = plane(0xC2, cta.lat + 0.01, cta.lon, 200, 0);
        std::strcpy(byMap.callsign, "AZA6");
        t.beginSnapshot();
        t.add(byPhone, 0);
        t.add(byMap, 0);
        t.endSnapshot();
        ui.render(fb, st, now += 100);
        CHECK(host.alertRoutes == std::vector<std::string>({"AZA6"}));
        CHECK(host.route.empty());  // nothing asked the way the flight's page asks

        // The map follows the phone: the alerts look from the phone.
        s.activePlace = Settings::kFollowPhone;
        CHECK_NEAR(ui.queryRadiusKm(), 10, 1e-3);
        t.beginSnapshot();
        t.add(byPhone, 0);
        t.add(byMap, 0);
        t.endSnapshot();
        ui.render(fb, st, now += 100);
        CHECK(host.alertRoutes == std::vector<std::string>({"AZA6", "AZA5"}));
        CHECK(host.route.empty());

        // The route comes; at the next snapshot the note is on the screen, over the dimmed light.
        routes.put(knownRoute("AZA5", "FCO", fco, "CTA", cta));
        Aircraft byPhone2 = byPhone;
        std::strcpy(byPhone2.callsign, "AZA7");
        byPhone2.hex = 0xC3;
        byPhone2.pos.lat += 0.01;
        routes.put(knownRoute("AZA7", "CTA", cta, "FCO", fco));
        s.dimAfterSec = 30;
        ui.render(fb, st, now += 31000);  // dimmed: nobody touched a key
        CHECK(host.backlight < s.brightness);
        t.beginSnapshot();
        t.add(byPhone, 0);
        t.add(byPhone2, 0);
        t.add(byMap, 0);
        t.endSnapshot();
        ui.render(fb, st, now += 100);
        CHECK(ui.routeAlertOnScreen() && !std::strcmp(ui.routeAlertText(), "BZZ"));
        CHECK(host.backlight == s.brightness);

        // A press only closes the note: the zoom stays; the second note follows.
        const uint8_t zoom = s.zoom;
        ui.key(Key::Left, now += 100);
        CHECK(s.zoom == zoom && ui.routeAlertOnScreen());
        ui.render(fb, st, now += 100);
        ui.key(Key::Ok, now += 100);
        CHECK(!ui.routeAlertOnScreen() && ui.screen() == Ui::Screen::Map && ui.selected() == 0);
        ui.key(Key::Left, now += 100);
        CHECK(s.zoom == zoom - 1);  // and now the keys are the map's again

        // Without the phone the middle of the map is where the alerts look from.
        st.phoneConnected = false;
        ui.render(fb, st, now += 100);
        CHECK(ui.queryRadiusKm() >= 10 && ui.queryRadiusKm() < 20);
    }

    // With the display asleep the alerts still watch: rarely, 15 km around the user.
    {
        Settings s;
        s.setDefaults();
        s.places[0].pos = cta;
        s.screenTimeoutSec = 60;
        s.dimAfterSec = 0;
        s.offAfterSec = 0;
        Traffic t;
        RouteCache routes;
        AlertHost host;
        Ui ui(s, t, routes, nullptr, host);
        std::vector<Color> px(kScreenW * kScreenH, 0);
        Canvas fb(px.data(), kScreenW, kScreenH);
        Status st;
        st.link = LinkKind::Wifi;
        st.hasData = true;
        st.version = "test";
        uint32_t now = 1000;
        ui.render(fb, st, now);
        ui.render(fb, st, now += 61000);
        CHECK(!ui.displayOn() && !ui.routeAlertsWatchAsleep());  // no alerts: nothing is downloaded, as before

        RouteAlerts rules;
        rules.setDefaults();
        ui.setRouteAlerts(&rules);
        CHECK(ui.routeAlertsWatchAsleep());
        CHECK_NEAR(ui.queryRadiusKm(), RouteAlertWatch::kRadiusAsleepKm, 1e-3);
        CHECK(distanceKm(ui.queryCenter(), cta) < 1e-3);
        rules.count = 0;  // on, but no rule: as switched off
        CHECK(!ui.routeAlertsWatchAsleep());
        rules.count = 1;
        rules.enabled = false;
        CHECK(!ui.routeAlertsWatchAsleep());
        rules.enabled = true;

        // An aircraft of Catania 12 km away: announced asleep, and the display wakes.
        Aircraft far = plane(0xD1, cta.lat + 0.11, cta.lon, 200, 0);
        std::strcpy(far.callsign, "AZA9");
        routes.put(knownRoute("AZA9", "FCO", fco, "CTA", cta));
        t.beginSnapshot();
        t.add(far, 0);
        t.endSnapshot();
        ui.render(fb, st, now += 120000);
        CHECK(ui.displayOn() && ui.routeAlertOnScreen() && host.backlight == s.brightness);
        CHECK(!ui.routeAlertsWatchAsleep());

        // Nobody at the keys: asleep again after the usual time, the note still waiting;
        // the first press wakes the display, the second closes the note.
        ui.render(fb, st, now += 61000);
        CHECK(!ui.displayOn() && ui.routeAlertsWatchAsleep() && ui.routeAlertOnScreen());
        ui.key(Key::Ok, now += 100);
        CHECK(ui.displayOn() && ui.routeAlertOnScreen());
        ui.key(Key::Ok, now += 100);
        CHECK(!ui.routeAlertOnScreen());

        // Awake, 12 km is too far: the circle is 10 km again.
        Aircraft far2 = far;
        far2.hex = 0xD2;
        std::strcpy(far2.callsign, "AZA8");
        routes.put(knownRoute("AZA8", "CTA", cta, "FCO", fco));
        t.beginSnapshot();
        t.add(far2, 0);
        t.endSnapshot();
        ui.render(fb, st, now += 1000);
        CHECK(ui.displayOn() && !ui.routeAlertOnScreen());
    }

    // An alert that wakes the display is not a key: Sleep counts from it, Auto
    // off still from the last key.
    {
        Settings s;
        s.setDefaults();
        s.places[0].pos = cta;
        s.screenTimeoutSec = 120;
        s.dimAfterSec = 30;
        s.offAfterSec = 600;
        Traffic t;
        RouteCache routes;
        AlertHost host;
        Ui ui(s, t, routes, nullptr, host);
        RouteAlerts rules;
        rules.setDefaults();
        ui.setRouteAlerts(&rules);
        std::vector<Color> px(kScreenW * kScreenH, 0);
        Canvas fb(px.data(), kScreenW, kScreenH);
        Status st;
        st.link = LinkKind::Wifi;
        st.hasData = true;
        st.version = "test";
        const uint32_t key = 1000;
        ui.render(fb, st, key);
        ui.key(Key::Ok, key);  // the last key
        ui.render(fb, st, key + 121000);
        CHECK(!ui.displayOn());

        Aircraft near = plane(0xE1, cta.lat + 0.05, cta.lon, 200, 0);
        std::strcpy(near.callsign, "AZA3");
        routes.put(knownRoute("AZA3", "FCO", fco, "CTA", cta));
        t.beginSnapshot();
        t.add(near, 0);
        t.endSnapshot();
        const uint32_t woke = key + 550000;
        ui.render(fb, st, woke);
        CHECK(ui.displayOn() && ui.routeAlertOnScreen() && host.backlight == s.brightness);
        ui.render(fb, st, woke + 20000);
        CHECK(host.backlight == s.brightness);  // the dimming counts from the alert too
        CHECK(host.powerOffs == 0);

        // Ten minutes after the last key: Auto off, though the alert came 51 s ago
        // and the display is still on.
        ui.render(fb, st, key + 601000);
        CHECK(host.powerOffs == 1 && ui.displayOn());
        // Sleep: two minutes after the alert, not after the key.
        ui.render(fb, st, woke + 119000);
        CHECK(ui.displayOn());
        ui.render(fb, st, woke + 121000);
        CHECK(!ui.displayOn() && ui.routeAlertOnScreen());

        // A key is a key: both timers start again from it.
        const uint32_t again = woke + 200000;
        ui.key(Key::Ok, again);
        ui.render(fb, st, again + 119000);
        CHECK(ui.displayOn() && host.powerOffs == 1);
        ui.render(fb, st, again + 601000);
        CHECK(host.powerOffs == 2);
    }
}

int main() {
    testGeo();
    testCanvas();
    testJson();
    testTraffic();
    testTrails();
    testTrailsOnTheMap();
    testSettings();
    testProtocol();
    testFileMessages();
    testFileReceiver();
    testDataList();
    testBasemap();
    testDetailedMap();
    testRunways();
    testMapFile();
    testUi();
    testCardDownload();
    testAircraftInfo();
    testAircraftPage();
    testRouteProgress();
    testRoutePage();
    testInflate();
    testRelief();
    testReliefOnMap();
    testMapLanguage();
    testKeys();
    testNoLinkNotice();
    testTextFits();
    testPhoneLink();
    testProviders();
    testFormat();
    testGzip();
    testRouteAlerts();
    std::printf("%d checks, %d failed\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
