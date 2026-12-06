// Aircraft store with dead reckoning, plus the route cache.
#pragma once

#include <cstdint>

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

class Traffic {
public:
    static constexpr int kMax = 800;  // the widest view over the busiest airspace is 600-1000
    static constexpr float kMaxCoastSec = 90;  // stop extrapolating after this long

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

private:
    int indexOf(uint32_t hex) const;

    Aircraft items_[kMax];
    bool seen_[kMax] = {};
    int n_ = 0;
    uint32_t generation_ = 0;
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
