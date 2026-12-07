// Aircraft store with dead reckoning, plus the route cache.
#pragma once

#include <cstdint>
#include <memory>

#include "pr/geo.h"

namespace pr {

struct Aircraft {
    uint32_t hex = 0;        // ICAO 24-bit address
    char callsign[9] = {};   // trimmed; empty when unknown
    char type[5] = {};       // ICAO type designator, e.g. A320
    char reg[10] = {};       // registration
    LatLon pos;              // current (dead-reckoned) position
    int32_t altFt = 0;
    float gsKt = 0;          // ground speed
    float trackDeg = 0;      // clockwise from north
    int16_t vrateFpm = 0;    // vertical rate, feet per minute
    uint8_t category = 0;    // ADS-B emitter category, e.g. 0xA3; 0 when unknown
    uint8_t emergency = 0;   // from the transponder code: 1 = 7500 (hijack), 2 = 7600 (no radio), 3 = 7700 (emergency)
    bool onGround = false;
    bool hasTrack = false;
    float coastSec = 0;      // seconds of dead reckoning since the last report

    // The transponder codes every controller reads as "something is wrong".
    static uint8_t emergencyOf(const char* squawk);
    static const char* squawkOf(uint8_t emergency);  // "7700"; "" for none

    // Callsign if known, otherwise registration, otherwise the hex address.
    const char* label(char* buf, int cap) const;
};

// A point of the path an aircraft has flown, and how long ago it was there.
struct TrailSample {
    LatLon pos;
    float ageSec = 0;
};

class Traffic {
public:
    static constexpr int kMax = 800;  // the widest view over the busiest airspace is 600-1000
    static constexpr float kMaxCoastSec = 90;  // stop extrapolating after this long

    // The path of each aircraft is kept as the reports draw it: the services
    // say only where an aircraft is now. A point is kept where the aircraft
    // turns, and one every kTrailEverySec while it flies straight, so that
    // kTrailPoints of them go back a quarter of an hour of cruise and still
    // follow every bend of an approach.
    static constexpr int kTrailPoints = 32;
    static constexpr float kTrailEverySec = 45;
    static constexpr float kTrailTurnDeg = 5;
    // An aircraft not heard of for this long starts a new path: what it did
    // in between is not known (the display rested, or it flew out and back).
    static constexpr float kTrailGapSec = 120;
    static constexpr int kTrailSamples = kTrailPoints + 2;  // the most trail() gives: now, the latest report, the points

    void clear();
    // A snapshot replaces the whole picture: aircraft missing from it are dropped.
    void beginSnapshot();
    // `ageSec` is how old the reported position already is.
    void add(const Aircraft& report, float ageSec);
    void endSnapshot();

    // Moves every aircraft forward along its track.
    void advance(float dtSec);

    int count() const { return n_; }
    const Aircraft& at(int i) const { return items_[i]; }
    const Aircraft* find(uint32_t hex) const;
    uint32_t generation() const { return generation_; }  // bumped by every snapshot

    // Where `a` (one of this store's aircraft) has been, newest first: from
    // where it is now back to `maxAgeSec` ago, the last sample cut at exactly
    // that age when the path goes further back. Returns how many samples, at
    // most `cap` (kTrailSamples are always enough); 1 when no path is known.
    int trail(const Aircraft& a, float maxAgeSec, TrailSample* out, int cap) const;
    // Where it was `ageSec` ago along that path; false when the path does not
    // go back that far.
    bool trailAt(const Aircraft& a, float ageSec, LatLon& out) const;

private:
    struct TrailPoint {
        float lat = 0, lon = 0;
        uint32_t ds = 0;  // when, in tenths of a second of this store's clock
    };
    // The points kept, in a ring, and the latest report: that one is kept
    // only if the next shows a turn after it, or enough time has passed.
    struct Trail {
        TrailPoint kept[kTrailPoints];
        TrailPoint latest;
        float keptTrackDeg = 0;    // the heading at the newest point kept
        float latestTrackDeg = 0;
        uint8_t head = 0;          // where the next point kept goes
        uint8_t count = 0;         // points kept
        bool hasLatest = false;
    };

    int indexOf(uint32_t hex) const;
    void record(int i);
    int path(int i, TrailSample* out) const;  // the whole of it, newest first

    Aircraft items_[kMax];
    bool seen_[kMax] = {};
    int n_ = 0;
    uint32_t generation_ = 0;
    double clockSec_ = 0;  // runs with advance()
    // Not part of the object: a third of a megabyte, which on the device must
    // come from the external memory. Made at the first report; without it
    // (no memory) there are no paths, and everything else works.
    std::unique_ptr<Trail[]> trails_;
    bool trailsTried_ = false;
};

struct Route {
    char callsign[9] = {};
    char from[4] = {};       // IATA codes
    char to[4] = {};
    char fromName[17] = {};  // city names
    char toName[17] = {};
    char airline[17] = {};
    bool hasAirports = false;  // fromPos and toPos are known
    LatLon fromPos, toPos;
    // False when the aircraft is nowhere near this route: the entry is stale.
    bool fits(const LatLon& aircraft) const {
        return !hasAirports || routePlausible(fromPos, toPos, aircraft);
    }
    enum class State : uint8_t { Unknown, Pending, Known, NotFound } state = State::Unknown;
    uint32_t stamp = 0;      // for least-recently-used eviction
    uint32_t askedAtMs = 0;  // when a Pending entry was requested
};

// How far along its route an aircraft is, for a route whose two airports are
// known: the way done and the way left, each in a straight line, and in how
// many minutes it would land (-1 when that cannot be said).
struct RouteProgress {
    double flownKm = 0, toGoKm = 0;
    int minutesLeft = -1;
};
// The minutes are an estimate. Cruising, or near the end: straight to the
// airport at the speed it has. Still climbing out: at the speed an aircraft of
// its kind cruises at (`engineKind`: 'J' a jet, 'T' a turboprop; anything else,
// no estimate). A tenth and five minutes more for the way down and round to
// the runway; past twenty minutes, to the nearest five. None for an aircraft
// on the ground, too slow to be on its way, or flying away from there.
RouteProgress routeProgress(const Aircraft& a, const Route& r, char engineKind);

class RouteCache {
public:
    static constexpr int kSize = 24;

    const Route* find(const char* callsign);
    // Marks a callsign as requested. Returns false if it was already known or pending.
    bool markPending(const char* callsign, uint32_t nowMs);
    // Forgets the requests that got no answer in `timeoutMs`: the request or the
    // answer was lost on the way, and the next look at that flight asks again.
    void expirePending(uint32_t nowMs, uint32_t timeoutMs);
    void put(const Route& route);  // state must be Known or NotFound
    // Drops an entry, so that the next selection asks again (the lookup could not be done).
    void forget(const char* callsign);

private:
    Route* slot(const char* callsign, bool create);

    Route items_[kSize];
    uint32_t clock_ = 0;
};

}  // namespace pr
