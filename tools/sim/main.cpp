// PC simulator: runs the real interface code and saves what the display would show.
//
//   pr_sim --map out/basemap.prmap --traffic sample.json --out shot.png
//   pr_sim --map out/basemap.prmap --traffic sample.json --sheet sheet.png
//
// Options:
//   --map FILE       basemap produced by tools/basemap (optional)
//   --card           read the map the way the device reads it from the SD card
//                    (through a file and a cache) and print what each view cost
//   --relief FILE    relief produced by tools/relief (optional): the land is
//                    shaded with it, as on a device whose SD card has it
//   --relief-style N how: 0 not at all, 1 shaded (default), 2 tinted too
//   --aircraft FILE  aircraft tables produced by tools/aircraft (optional): with
//                    them a flight's pages include the aircraft's
//   --traffic FILE   JSON answer from adsb.lol / adsb.fi (optional)
//   --lat N --lon N  centre of the view (default: first place in the settings)
//   --zoom N         0 (widest) .. 7
//   --keys L,R,O,H,B keys pressed before the shot (H = long press of OK, B = both side keys)
//   --scene ID       one of the contact sheet's scenes (zoom, keys and state):
//                    zoom0..zoom7, airport, relief, select, detail, route, aircraft, menu, info, card, pairing,
//                    nolink, emergency... (an unknown ID lists them all)
//   --link wifi|phone|none
//   --lang en|it     language of the interface (default en)
//   --advance SEC    dead-reckon the traffic forward before drawing
//   --history SEC    how long the aircraft have been watched (default 600, 0 for
//                    a device just switched on). The traffic file holds one
//                    moment: the paths that led to it are made up, straight for
//                    most aircraft and with a turn for some
//   --trails N       whose path is drawn: 0 the selected aircraft's (default),
//                    1 a tail for all, 2 radar style
//   --runways N      the runways: 0 off, 1 on, 2 with the dotted lines aircraft
//                    land along (default)
//   --scale N        enlargement of the saved image (default 3)
//   --out FILE       single screenshot
//   --sheet FILE     contact sheet with every screen
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "png.h"
#include "pr/adsb_json.h"
#include "pr/basemap.h"
#include "pr/relief.h"
#include "pr/ui.h"

using namespace pr;

namespace {

struct SimHost : Host {
    bool verbose = false;
    RouteCache* routes = nullptr;
    void viewChanged() override {
        if (verbose) std::fprintf(stderr, "[host] view changed\n");
    }
    void requestRoute(const char* callsign) override {
        if (verbose) std::fprintf(stderr, "[host] route requested: %s\n", callsign);
    }
    void setBacklight(uint8_t pct) override {
        if (verbose) std::fprintf(stderr, "[host] backlight %d%%\n", pct);
    }
    void powerOff() override {
        if (verbose) std::fprintf(stderr, "[host] power off\n");
    }
};

std::vector<uint8_t> readFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

void addAircraft(void* ctx, const Aircraft& a, float age) {
    static_cast<Traffic*>(ctx)->add(a, age);
}

struct Frame {
    std::vector<Color> px = std::vector<Color>(kScreenW * kScreenH);
};

// Copies a frame into an RGB image at (ox, oy), enlarged `scale` times.
void blit(std::vector<uint8_t>& rgb, int imgW, const Frame& f, int ox, int oy, int scale) {
    for (int y = 0; y < kScreenH; ++y) {
        for (int x = 0; x < kScreenW; ++x) {
            const Color c = f.px[y * kScreenW + x];
            const uint8_t r = uint8_t(((c >> 11) & 31) * 255 / 31);
            const uint8_t g = uint8_t(((c >> 5) & 63) * 255 / 63);
            const uint8_t b = uint8_t((c & 31) * 255 / 31);
            for (int sy = 0; sy < scale; ++sy) {
                for (int sx = 0; sx < scale; ++sx) {
                    uint8_t* p = &rgb[(size_t(oy + y * scale + sy) * imgW + ox + x * scale + sx) * 3];
                    p[0] = r;
                    p[1] = g;
                    p[2] = b;
                }
            }
        }
    }
}

struct Options {
    std::string map, relief, aircraft, traffic, out, sheet, keys, scene, link = "wifi";
    Language language = Language::English;
    double lat = 0, lon = 0;
    bool hasCenter = false;
    int zoom = -1, scale = 3;
    float advance = 0;
    float history = 600;
    int trails = -1;
    int runways = -1;
    int reliefStyle = -1;
    bool verbose = false;
    bool card = false;
};

struct World {
    Settings settings;
    Traffic traffic;

    // Gives the aircraft in the store the reports that would have led to
    // where they are, one every 8 seconds for `seconds`: the store keeps
    // their paths from them, as it does on the device. Made up: each flew
    // straight to where it is, except that one in three (by its address)
    // turned through a quarter of a circle a minute or two before.
    void watchedFor(float seconds) {
        constexpr float kEvery = 8;
        const int steps = int(seconds / kEvery);
        std::vector<Aircraft> now;
        for (int i = 0; i < traffic.count(); ++i) now.push_back(traffic.at(i));
        // then[k][i]: aircraft i, k reports ago.
        std::vector<std::vector<Aircraft>> then(size_t(steps) + 1, now);
        for (size_t i = 0; i < now.size(); ++i) {
            const float turn = now[i].hex % 3 == 0 ? (now[i].hex % 2 ? 1.0f : -1.0f) : 0.0f;  // degrees a second
            Aircraft a = now[i];
            for (int k = 1; k <= steps; ++k) {
                if (a.hasTrack && a.gsKt > 0) {
                    a.pos = advance(a.pos, a.trackDeg + 180, double(a.gsKt) * kKmPerNm * kEvery / 3600.0);
                    const float ago = float(k) * kEvery;
                    if (ago > 40 && ago <= 130) a.trackDeg -= turn * kEvery;
                }
                then[size_t(k)][i] = a;
            }
        }
        traffic.clear();
        for (int k = steps; k >= 0; --k) {
            traffic.beginSnapshot();
            for (const Aircraft& a : then[size_t(k)]) traffic.add(a, 0);
            traffic.endSnapshot();
            if (k > 0) traffic.advance(kEvery);
        }
    }

    RouteCache routes;
    std::vector<uint8_t> mapBytes;
    std::unique_ptr<MemoryMapSource> mapSource;
    std::unique_ptr<FileMapSource> mapFile;
    Basemap map;
    FileMapSource reliefFile{256 * 1024, 0};  // read as the device reads it: a tile at a time
    Relief relief;
    std::vector<uint8_t> aircraftBytes;
    AircraftInfo aircraftInfo;
    SimHost host;
    Status status;
    uint32_t now = 1000;

    explicit World(const Options& o) {
        settings.setDefaults();
        if (o.hasCenter) {
            settings.places[0].pos = {o.lat, o.lon};
            std::strcpy(settings.places[0].name, "HOME");
        }
        if (o.zoom >= 0) settings.zoom = uint8_t(o.zoom);
        settings.language = o.language;
        if (o.trails >= 0) settings.trails = Trails(o.trails);
        if (o.runways >= 0) settings.runways = Runways(o.runways);
        if (o.reliefStyle >= 0) settings.relief = ReliefStyle(o.reliefStyle);
        settings.sanitize();
        if (!o.map.empty() && o.card) {
            mapFile.reset(new FileMapSource());
            if (!mapFile->open(o.map.c_str()) || !map.open(mapFile.get())) {
                std::fprintf(stderr, "warning: %s is not a valid basemap\n", o.map.c_str());
            } else {
                std::fprintf(stderr, "opening the map: %u reads, %u KB, %u KB kept\n", unsigned(mapFile->fileReads()),
                             unsigned(mapFile->fileBytes() / 1024), unsigned(mapFile->bytesInMemory() / 1024));
            }
        } else if (!o.map.empty()) {
            mapBytes = readFile(o.map);
            mapSource.reset(new MemoryMapSource(mapBytes.data(), uint32_t(mapBytes.size())));
            if (!map.open(mapSource.get())) std::fprintf(stderr, "warning: %s is not a valid basemap\n", o.map.c_str());
        }
        if (!o.relief.empty()) {
            if (reliefFile.open(o.relief.c_str()) && relief.open(&reliefFile)) map.setRelief(&relief);
            else std::fprintf(stderr, "warning: %s is not a valid relief\n", o.relief.c_str());
        }
        if (!o.aircraft.empty()) {
            aircraftBytes = readFile(o.aircraft);
            if (!aircraftInfo.open(aircraftBytes.data(), aircraftBytes.size())) {
                std::fprintf(stderr, "warning: %s is not a valid file of aircraft tables\n", o.aircraft.c_str());
            }
        }
        if (!o.traffic.empty()) {
            const std::vector<uint8_t> json = readFile(o.traffic);
            traffic.beginSnapshot();
            const int n = parseAircraftJson(reinterpret_cast<const char*>(json.data()), json.size(), addAircraft, &traffic);
            traffic.endSnapshot();
            if (n < 0) std::fprintf(stderr, "warning: %s is not a valid traffic file\n", o.traffic.c_str());
            else if (o.verbose) std::fprintf(stderr, "%d aircraft loaded\n", n);
            status.hasData = n >= 0;
            if (n > 0 && o.history > 0) watchedFor(o.history);
        }
        if (o.advance > 0) traffic.advance(o.advance);
        host.verbose = o.verbose;
        host.routes = &routes;
        status.link = o.link == "phone" ? LinkKind::Phone : o.link == "none" ? LinkKind::None : LinkKind::Wifi;
        status.phoneConnected = status.link == LinkKind::Phone;
        status.timeValid = true;
        status.hour = 21;
        status.minute = 42;
        status.batteryPct = 78;
        status.mapOk = map.ok();
        status.mapOnCard = map.ok() && mapFile != nullptr;  // read the way the device reads the card
        status.cardMb = 3780;  // a 4 GB card, nearly empty
        status.cardFreeMb = 3758;
        status.ssid = "HOME-2.4G";
        status.ip = "192.168.1.57";
        status.version = "0.2.0";
    }
};

void press(Ui& ui, const std::string& keys, uint32_t& now) {
    for (char k : keys) {
        now += 300;
        if (k == 'L') ui.key(Key::Left, now);
        else if (k == 'R') ui.key(Key::Right, now);
        else if (k == 'O') ui.key(Key::Ok, now);
        else if (k == 'H') ui.key(Key::OkLong, now);
        else if (k == 'B') ui.key(Key::Sides, now);
    }
}

Frame shoot(World& w, Ui& ui) {
    Frame f;
    Canvas c(f.px.data(), kScreenW, kScreenH);
    c.clear(0);
    w.now += 100;
    ui.render(c, w.status, w.now);
    return f;
}

// Gives the selected aircraft a known route, as the route service would.
void fakeRoute(World& w, Ui& ui) {
    const Aircraft* a = ui.selected() ? w.traffic.find(ui.selected()) : nullptr;
    if (!a || !a->callsign[0]) return;
    Route r;
    std::snprintf(r.callsign, sizeof r.callsign, "%s", a->callsign);
    std::strcpy(r.from, "FCO");
    std::strcpy(r.to, "CDG");
    std::strcpy(r.fromName, "Rome");  // as the services write them
    std::strcpy(r.toName, "Paris");
    std::strcpy(r.airline, "ITA AIRWAYS");
    r.hasAirports = true;
    r.fromPos = {41.8003, 12.2389};
    r.toPos = {49.0097, 2.5479};
    r.state = Route::State::Known;
    w.routes.put(r);
}

// The states the contact sheet shows, in its order. --scene takes one of them.
struct Scene {
    const char* id;
    const char* keys;
    int zoom;
    const char* mode;  // "", "route", "pair", "nolink", "wificonn", "loading", "stale", "update", "emergency",
                       // "incoming", "new", "uptodate", "download", "noanswer", "tails", "radar", "airport",
                       // "mountains"
};
const Scene kScenes[] = {
    {"zoom0", "", 0, ""},         {"zoom1", "", 1, ""},      {"zoom2", "", 2, ""},
    {"zoom3", "", 3, ""},         {"zoom4", "", 4, ""},      {"zoom5", "", 5, ""},
    {"zoom6", "", 6, ""},         {"zoom7", "", 7, ""},      {"airport", "", 7, "airport"},
    {"relief", "", 3, "mountains"},
    {"select", "O", 2, "route"},  {"select2", "OR", 2, ""},  {"detail", "OO", 2, "route"},
    {"detail-noroute", "ORO", 2, ""}, {"route", "OOR", 2, "route"}, {"aircraft", "OORR", 2, "route"}, {"menu", "H", 2, ""},  {"look", "HRRO", 4, ""},
    {"look-runways", "HRRORR", 4, ""},
    {"menu-down", "HRRRRRRRRRR", 2, ""}, {"info", "HRRRRRRRRRRRRO", 2, ""}, {"pairing", "", 2, "pair"},
    {"nolink", "", 2, "nolink"},  {"wifi-connecting", "", 2, "wificonn"}, {"loading", "", 2, "loading"},
    {"stale", "", 2, "stale"},    {"emergency", "", 2, "emergency"}, {"update", "", 2, "update"},
    {"card", "HRRRRRRRRRRRRRO", 2, "uptodate"}, {"card-format", "HRRRRRRRRRRRRRORO", 2, "uptodate"},
    {"card-incoming", "HRRRRRRRRRRRRRO", 2, "incoming"},
    {"card-new", "HRRRRRRRRRRRRRO", 2, "new"},
    {"card-download", "HRRRRRRRRRRRRRO", 2, "download"},
    {"card-noanswer", "HRRRRRRRRRRRRRO", 2, "noanswer"},
    {"move", "BROOR", 2, ""},     {"menu-moved", "BOBH", 2, ""},
    {"trails-all", "", 3, "tails"}, {"trails-radar", "", 3, "radar"}, {"trail", "O", 3, ""},
};
const int kSceneCount = int(sizeof(kScenes) / sizeof(kScenes[0]));

const Scene* findScene(const std::string& id) {
    for (const Scene& s : kScenes) {
        if (id == s.id) return &s;
    }
    return nullptr;
}

// Draws one scene: the world of `o` at the scene's zoom, in the scene's state,
// after its keys.
Frame sceneFrame(const Options& o, const Scene& scene) {
    Options so = o;
    so.zoom = scene.zoom;
    const std::string mode = scene.mode;
    if (mode == "wificonn" || mode == "loading") so.traffic.clear();
    World w(so);
    Ui ui(w.settings, w.traffic, w.routes, &w.map, w.host);
    ui.setAircraftInfo(&w.aircraftInfo);
    if (mode == "tails") w.settings.trails = Trails::All;
    if (mode == "radar") w.settings.trails = Trails::Radar;
    if (mode == "pair") w.status.passkey = 482913;
    if (mode == "nolink") {
        w.status.link = LinkKind::None;
        w.status.dataAgeSec = 130;
    }
    if (mode == "wificonn") {
        w.status.link = LinkKind::None;
        w.status.wifiConnecting = true;
    }
    if (mode == "stale") w.status.dataAgeSec = 75;
    if (mode == "airport") {
        w.settings.places[0].pos = {41.8030, 12.2520};  // Rome Fiumicino, between its runways
        w.settings.alertOverhead = false;               // the sample's flight is right there: its note would cover them
    }
    if (mode == "mountains") w.settings.places[0].pos = {42.42, 13.52};  // the Gran Sasso, east of Rome: with --relief, its slopes
    if (mode == "update") w.status.updatePercent = 40;
    if (mode == "incoming") w.status.cardIncomingPct = 45;
    // What the project's list of files says of the card's, with Wi-Fi.
    if (mode == "uptodate") w.status.dataNews = DataNews::UpToDate;
    if (mode == "new") {
        w.status.dataNews = DataNews::New;
        w.status.dataNewKb = 21748;  // the detailed map
    }
    if (mode == "download") {  // ... what is new on its way...
        w.status.dataNews = DataNews::New;
        w.status.cardIncomingPct = 45;
        w.status.cardIncomingFromWifi = true;
    }
    if (mode == "noanswer") w.status.dataNews = DataNews::NoAnswer;  // ... or the list that did not come
    if (mode == "emergency" && w.traffic.count() > 0) {
        // One of the aircraft in the sample declares an emergency.
        std::vector<Aircraft> all;
        for (int k = 0; k < w.traffic.count(); ++k) all.push_back(w.traffic.at(k));
        size_t which = 0;  // the one nearest to the centre: it is in the picture
        for (size_t k = 1; k < all.size(); ++k) {
            if (distanceKm(ui.center(), all[k].pos) < distanceKm(ui.center(), all[which].pos)) which = k;
        }
        all[which].emergency = 3;
        w.traffic.beginSnapshot();
        for (const Aircraft& a : all) w.traffic.add(a, 0);
        w.traffic.endSnapshot();
    }
    const std::string keys = scene.keys;
    shoot(w, ui);  // as on the device, a frame comes before any key: the interface knows the status
    // The route arrives after the first selection, before any further key.
    if (mode == "route" && !keys.empty()) {
        press(ui, keys.substr(0, 1), w.now);
        fakeRoute(w, ui);
        press(ui, keys.substr(1), w.now);
    } else {
        press(ui, keys, w.now);
    }
    return shoot(w, ui);
}

int runSheet(const Options& o) {
    const int cols = 6, rows = (kSceneCount + cols - 1) / cols, gap = 6, scale = o.scale;
    const int imgW = cols * (kScreenW * scale + gap) + gap;
    const int imgH = rows * (kScreenH * scale + gap) + gap;
    std::vector<uint8_t> rgb(size_t(imgW) * imgH * 3, 40);
    for (int i = 0; i < kSceneCount; ++i) {
        const Frame f = sceneFrame(o, kScenes[i]);
        blit(rgb, imgW, f, gap + (i % cols) * (kScreenW * scale + gap), gap + (i / cols) * (kScreenH * scale + gap), scale);
    }
    if (!writePng(o.sheet, imgW, imgH, rgb)) {
        std::fprintf(stderr, "cannot write %s\n", o.sheet.c_str());
        return 1;
    }
    std::printf("%s: %d screens, %dx%d\n", o.sheet.c_str(), kSceneCount, imgW, imgH);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--map") o.map = next();
        else if (a == "--aircraft") o.aircraft = next();
        else if (a == "--traffic") o.traffic = next();
        else if (a == "--out") o.out = next();
        else if (a == "--sheet") o.sheet = next();
        else if (a == "--keys") o.keys = next();
        else if (a == "--scene") o.scene = next();
        else if (a == "--link") o.link = next();
        else if (a == "--lat") { o.lat = std::atof(next()); o.hasCenter = true; }
        else if (a == "--lon") { o.lon = std::atof(next()); o.hasCenter = true; }
        else if (a == "--zoom") o.zoom = std::atoi(next());
        else if (a == "--scale") o.scale = std::max(1, std::atoi(next()));
        else if (a == "--advance") o.advance = float(std::atof(next()));
        else if (a == "--history") o.history = float(std::atof(next()));
        else if (a == "--trails") o.trails = std::atoi(next());
        else if (a == "--runways") o.runways = std::atoi(next());
        else if (a == "--relief") o.relief = next();
        else if (a == "--relief-style") o.reliefStyle = std::atoi(next());
        else if (a == "--verbose") o.verbose = true;
        else if (a == "--card") o.card = true;
        else if (a == "--lang") {
            const std::string l = next();
            if (l == "en") o.language = Language::English;
            else if (l == "it") o.language = Language::Italian;
            else {
                std::fprintf(stderr, "--lang: en or it\n");
                return 2;
            }
        }
        else {
            std::fprintf(stderr, "unknown option %s (see the comment at the top of tools/sim/main.cpp)\n", a.c_str());
            return 2;
        }
    }
    if (!o.sheet.empty()) return runSheet(o);
    if (o.out.empty()) {
        std::fprintf(stderr, "nothing to do: give --out FILE or --sheet FILE\n");
        return 2;
    }
    Frame f;
    if (!o.scene.empty()) {
        const Scene* scene = findScene(o.scene);
        if (!scene) {
            std::fprintf(stderr, "--scene: one of");
            for (const Scene& s : kScenes) std::fprintf(stderr, " %s", s.id);
            std::fprintf(stderr, "\n");
            return 2;
        }
        f = sceneFrame(o, *scene);
    } else {
        World w(o);
        Ui ui(w.settings, w.traffic, w.routes, &w.map, w.host);
        ui.setAircraftInfo(&w.aircraftInfo);
        std::string keys;
        for (char ch : o.keys) {
            if (ch != ',') keys += ch;
        }
        shoot(w, ui);  // as on the device, a frame comes before any key
        press(ui, keys, w.now);
        const uint32_t reads0 = w.mapFile ? w.mapFile->fileReads() : 0, bytes0 = w.mapFile ? w.mapFile->fileBytes() : 0;
        f = shoot(w, ui);
        if (w.mapFile) {
            std::fprintf(stderr, "this view, cold: %u reads, %u KB\n", unsigned(w.mapFile->fileReads() - reads0),
                         unsigned((w.mapFile->fileBytes() - bytes0) / 1024));
        }
    }
    const int imgW = kScreenW * o.scale, imgH = kScreenH * o.scale;
    std::vector<uint8_t> rgb(size_t(imgW) * imgH * 3);
    blit(rgb, imgW, f, 0, 0, o.scale);
    if (!writePng(o.out, imgW, imgH, rgb)) {
        std::fprintf(stderr, "cannot write %s\n", o.out.c_str());
        return 1;
    }
    std::printf("%s: %dx%d\n", o.out.c_str(), imgW, imgH);
    return 0;
}
