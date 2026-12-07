// Reader and renderer for the on-device vector basemap (.prmap).
// The file format is documented in tools/basemap/FORMAT.md.
#pragma once

#include <cstdint>
#include <vector>

#include "pr/canvas.h"
#include "pr/geo.h"
#include "pr/strings.h"

namespace pr {

class Relief;

constexpr uint16_t kMapFormatVersion = 2;  // the one this reader reads

// Where the map bytes come from. Today a memory-mapped flash partition; an
// SD card source only has to implement read() with its own buffer.
class MapSource {
public:
    virtual ~MapSource() = default;
    // Returns `len` bytes starting at `offset`, or nullptr. The pointer stays
    // valid only until the next call.
    virtual const uint8_t* read(uint32_t offset, uint32_t len) = 0;
    virtual uint32_t size() const = 0;
    // A hint from the reader: this range (an index, a list of names) is read
    // again at every redraw. A slow source may keep it in memory.
    virtual void keep(uint32_t offset, uint32_t len) { (void)offset; (void)len; }
};

class MemoryMapSource : public MapSource {
public:
    MemoryMapSource(const uint8_t* data, uint32_t size) : data_(data), size_(size) {}
    const uint8_t* read(uint32_t offset, uint32_t len) override {
        return (uint64_t(offset) + len <= size_) ? data_ + offset : nullptr;
    }
    uint32_t size() const override { return size_; }

private:
    const uint8_t* data_;
    uint32_t size_;
};

// A map in a file: the SD card on the device, the disk on the PC. A card is
// slow and the renderer asks for the same pieces again whenever the view moves
// a little, so what was read stays in memory for a while.
class FileMapSource : public MapSource {
public:
    // `cacheBytes` bounds what is remembered of ordinary reads; the ranges
    // named with keep() come on top, up to `keepBytes`.
    explicit FileMapSource(uint32_t cacheBytes = 1024 * 1024, uint32_t keepBytes = 2 * 1024 * 1024);
    ~FileMapSource() override;
    FileMapSource(const FileMapSource&) = delete;
    FileMapSource& operator=(const FileMapSource&) = delete;

    bool open(const char* path);
    // Lets go of the file (the card is being unmounted) and of what was
    // remembered. reopen() takes the same file again.
    void close();
    bool reopen();
    // True after a read failed: the card was taken out, or went bad. Nothing
    // more is asked of the file until reopen(), so a missing card costs one
    // failure and not one at every redraw.
    bool failed() const { return failed_; }

    const uint8_t* read(uint32_t offset, uint32_t len) override;
    uint32_t size() const override { return size_; }
    void keep(uint32_t offset, uint32_t len) override;

    uint32_t fileReads() const { return fileReads_; }      // how many times the file itself was read
    uint32_t fileBytes() const { return fileBytes_; }      // ... and how many bytes that made
    uint32_t bytesInMemory() const { return cached_ + kept_; }

private:
    struct Piece {
        uint32_t offset = 0, len = 0;
        uint8_t* data = nullptr;
        uint32_t stamp = 0;  // of the latest use, for throwing away the oldest
        bool kept = false;
    };
    Piece* find(uint32_t offset, uint32_t len);
    Piece* load(uint32_t offset, uint32_t len, bool kept);
    void drop(size_t index);
    void dropAll();

    bool readAt(uint32_t offset, uint8_t* data, uint32_t len);

    int fd_ = -1;
    char path_[96] = {};
    uint32_t size_ = 0;
    bool failed_ = false;
    std::vector<Piece> pieces_;
    uint32_t cacheBytes_, keepBytes_;
    uint32_t cached_ = 0, kept_ = 0;
    uint32_t clock_ = 0;
    uint32_t fileReads_ = 0;
    uint32_t fileBytes_ = 0;
};

struct MapStyle {
    Color water = hex(0x0F1F2B);
    Color land = hex(0x22323B);
    Color urban = hex(0x2E414C);
    Color river = hex(0x0F1F2B);
    Color border = hex(0x4B5D69);
    Color label = hex(0x93A7B1);
    Color airport = hex(0xC9D6DD);
    Color halo = hex(0x0A1319);
    // Roads and railways exist only in the detailed map (the one for the SD
    // card). They are background: a shade away from the land, never brighter
    // than a border.
    Color motorway = hex(0x54584F);
    Color road = hex(0x3A4747);
    Color rail = hex(0x33424C);
    int maxPlaceRank = 4;    // show populated places with rank <= this
    int maxAirportRank = 4;  // same for airports
    int maxRoadRank = -1;    // 0 motorways, 1 main roads too, 2 every road; -1 none
    // Runways are what the map is for: as light as an airport's code, over the roads.
    Color runway = hex(0xC9D6DD);
    Color approach = hex(0x6F8794);
    int maxRunwaySize = -1;  // 0 the long ones, 1 the medium ones too, 2 every runway; -1 none
    int runwayWidth = 1;     // pixels
    // In the closest views instead: this many metres to a pixel, and each
    // runway as wide as it is (never less than a pixel). 0 = runwayWidth.
    float runwayMetersPerPx = 0;
    // The rest of an airport's ground, a step back from the runways: the
    // aprons as an area, the terminals on them, the taxiways as lines.
    Color apron = hex(0x3A4F5A);
    Color terminal = hex(0x8496A0);
    Color taxiway = hex(0x5F7885);
    bool showAprons = false;    // and the terminals with them, when the taxiways are shown too
    bool showTaxiways = false;
    // A dotted line this long out of each end of the long runways, along the
    // runway: where aircraft line up to land. 0 = none.
    float approachPx = 0;
    // An airport whose runways are drawn within this many pixels has its code
    // without the square: the runways say where it is. 0 = the square always.
    float runwayMarksPx = 0;
    bool showRail = false;
    bool showRivers = true;
    bool showUrban = true;
    // A place shows its name in this language, when the map has one for it.
    Language language = Language::English;
    // The shape of the land, when there is a relief to take it from
    // (Basemap::setRelief): as light and shadow, and with the high ground
    // lighter as well, towards `landHigh`.
    bool shadeLand = false;
    bool tintLand = false;
    Color landHigh = hex(0x4F6672);
};

enum class MapFeature : uint8_t {
    LandRing = 1,
    UrbanRing = 2,
    LakeRing = 3,
    RiverLine = 4,
    BorderLine = 5,
    // In the levels of detail that carry their own names (the detailed map):
    RoadLine = 6,      // importance: 0 motorway, 1 main road, 2 other
    RailLine = 7,
    TownName = 8,      // first point: the position; the following ones: the names, four bytes each
    AirfieldCode = 9,  // the same, with the code of a minor airfield
    // Two points. Importance: bits 0-1 the size (0 long, 1 medium, 2 short);
    // bits 2-5 the width in steps of 5 m (0 not known); bit 6, bit 7: the
    // first, the last point is an end of the runway itself, not where the
    // tile's edge cut it.
    RunwayLine = 10,
    // The rest of an airport's ground, in the detailed map:
    TaxiwayLine = 11,
    ApronRing = 12,     // where aircraft park
    TerminalRing = 13,  // the buildings passengers go through
};

struct MapAirport {
    LatLon pos;
    char iata[4];
    uint8_t rank;
};

class Basemap {
public:
    // Returns false when the source does not hold a valid map.
    bool open(MapSource* source);
    bool ok() const { return src_ != nullptr; }
    // Where the shape of the land comes from (nullptr: from nowhere). It is
    // another file than the map's, and stays across an open().
    void setRelief(Relief* relief) { relief_ = relief; }
    bool hasRelief() const;

    // Draws land, water, rivers and borders inside the canvas clip rectangle.
    void render(Canvas& canvas, const View& view, const MapStyle& style);
    // Draws airport and city labels on top. Labels never cover each other
    // nor the rectangles reserved with reserve().
    void renderLabels(Canvas& canvas, const View& view, const MapStyle& style);
    void clearReserved() { reserved_.clear(); }
    void reserve(int x0, int y0, int x1, int y1) { reserved_.push_back({x0, y0, x1, y1}); }
    // True when the area touches none of the labels drawn by the last
    // renderLabels(): lets the caller add its own text without covering them.
    bool labelAreaFree(int x0, int y0, int x1, int y1) const;
    // Of the cities and towns the view shows (inside the clip rectangle, at
    // the style's ranks, whether or not they found room for their name), the
    // name of the one nearest the middle, in `out`. False when it shows none.
    bool nearestName(const Canvas& canvas, const View& view, const MapStyle& style, char* out, size_t cap);

    uint32_t placeCount() const { return placesCount_; }
    uint32_t airportCount() const { return airportsCount_; }
    // True when the map has a level with roads and the names of small towns.
    bool detailed() const;

private:
    struct Lod {
        float tileDeg;
        uint16_t cols, rows;
        uint16_t flags;          // kLodHasNames
        uint32_t minMetersPerPx;
        uint32_t indexOffset;
    };
    struct LabelBox {
        int x0, y0, x1, y1;
    };
    // The tiles of one level that a view touches, and where they fall on the screen.
    struct TileSpan {
        const Lod* lod;
        int txMin, txMax, tyMin, tyMax;
        double ppLat, ppLon;
    };
    // A runway found in a tile (or the part of it there), in screen pixels:
    // drawn when every tile has had its land, since its dotted lines go
    // beyond its own.
    struct Runway {
        float ax, ay, bx, by;
        bool aIsEnd, bIsEnd;
        bool isLong;
        int width;  // pixels
    };
    // In one picture. Three times the most that the map puts in one (212, among
    // New Zealand's farm airstrips, counted when OpenStreetMap's runways came).
    static constexpr size_t kMaxRunways = 640;
    void drawRunways(Canvas& canvas, const MapStyle& style);
    void shadeLand(Canvas& canvas, const View& view, const MapStyle& style);
    bool runwayNear(int x, int y, float px) const;
    // A name found in a tile, waiting for its turn to be placed.
    struct Named {
        uint8_t rank;
        int16_t x, y;
        char text[23];  // a name is at most 22 bytes
    };
    static constexpr int kMaxNamed = 24;

    TileSpan span(const Canvas& canvas, const View& view) const;
    void tileRect(const TileSpan& s, const View& view, int tx, int ty, float& x0, float& y0, float& x1,
                  float& y1) const;
    void renderTile(Canvas& canvas, const Lod& lod, int tx, int ty, float x0, float y0, float x1,
                    float y1, const MapStyle& style);
    void collectNames(const Canvas& canvas, const View& view, const MapStyle& style);
    static void offer(Named* list, int& count, const Named& n);
    bool free(const LabelBox& b, const Canvas& canvas) const;
    bool placeLabel(Canvas& canvas, int x, int y, const char* text, Color color, Color halo);
    // A label with its marker: the code and a square for an airport, the name
    // and a dot for a city. False when it does not fit.
    bool placeAirport(Canvas& canvas, int x, int y, const char* code, const MapStyle& style);
    bool placeCity(Canvas& canvas, int x, int y, const char* name, const MapStyle& style);
    static bool onScreen(const Canvas& canvas, const View& view, const LatLon& pos, int& x, int& y);
    static bool airportCode(const uint8_t* record, char* code);

    MapSource* src_ = nullptr;
    Lod lods_[4] = {};
    int lodCount_ = 0;
    uint32_t placesOffset_ = 0, placesCount_ = 0;
    uint32_t airportsOffset_ = 0, airportsCount_ = 0;
    PolyFill fill_;
    std::vector<LabelBox> boxes_;
    std::vector<LabelBox> reserved_;
    std::vector<Runway> runways_;  // of the latest render()
    Relief* relief_ = nullptr;
    std::vector<uint8_t> shade_;   // from the relief, a byte for each pixel of the picture
    Named towns_[kMaxNamed];
    Named fields_[kMaxNamed];
    int townCount_ = 0, fieldCount_ = 0;
};

}  // namespace pr
