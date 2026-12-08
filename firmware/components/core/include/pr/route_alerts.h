// Route alerts: a note on the screen when an aircraft flying from or to an
// airport one cares about passes within 10 km of where one is ("BZZ" for the
// flights of Catania). The rules come from the app; the route of each flight
// from the same lookup the flight's page uses (adsbdb, through RouteCache).
#pragma once

#include <cstddef>
#include <cstdint>

#include "pr/geo.h"
#include "pr/traffic.h"

namespace pr {

// The fixed set of pictures a rule can show (pr/icons.h draws them).
enum class AlertIcon : uint8_t { Fly = 0, Plane, Heart, Star, House, Suitcase, Count };

struct RouteRule {
    enum class Kind : uint8_t {
        City = 0,  // flights from or to `from`
        Route,     // flights from `from` to `to`, in that direction only
        Count
    };
    static constexpr size_t kLabelChars = 8;   // characters on the screen
    static constexpr size_t kLabelBytes = 16;  // ... in UTF-8, as the message carries them

    Kind kind = Kind::City;
    char from[4] = {};  // IATA codes, capitals
    char to[4] = {};    // only for Kind::Route
    AlertIcon icon = AlertIcon::Fly;
    char label[kLabelBytes + 1] = {};
};

struct RouteAlerts {
    static constexpr int kMaxRules = 4;

    bool enabled = true;  // the one switch for every route alert
    uint8_t count = 0;
    RouteRule rules[kMaxRules];

    // A new device: on, with the flights of Catania.
    void setDefaults();
    // Makes every field legal (after loading or receiving the rules).
    void sanitize();
    // Something to look for: on, with at least one rule.
    bool active() const { return enabled && count > 0; }
};

// Whether a flight on `route`, seen at `aircraft`, is one `rule` announces. The
// route must be known with both airports' positions, and the aircraft must be
// where that route can take it (routePlausible): an old route in the database
// announces nothing.
bool ruleMatches(const RouteRule& rule, const Route& route, const LatLon& aircraft);

// The rules as the RouteAlertsSet and RouteAlerts messages carry them, after the
// type byte: u8 flags (bit 0 on), u8 number of rules, then for each rule
// u8 kind, 4 bytes from, 4 bytes to, u8 icon, 16 bytes label (zero padded).
constexpr size_t kRouteRuleBytes = 1 + 4 + 4 + 1 + RouteRule::kLabelBytes;
constexpr size_t kRouteAlertsMaxBytes = 2 + RouteAlerts::kMaxRules * kRouteRuleBytes;
size_t encodeRouteAlerts(const RouteAlerts& a, uint8_t* out, size_t cap);
// False when the bytes are not rules; `out` is then left as it was. Rules
// beyond the message's end are not read; what follows the last rule is ignored.
bool decodeRouteAlerts(const uint8_t* data, size_t len, RouteAlerts& out);

// How often the routes for the alerts may be asked for: one lookup at most
// every few seconds, and none while the service asked to be left alone (429).
class RouteLookupPace {
public:
    static constexpr uint32_t kEveryMs = 5000;
    static constexpr uint32_t kRestWhenNotSaidSec = 15 * 60;
    static constexpr uint32_t kRestMaxSec = 24 * 3600;

    // The time between two questions has passed (whoever is asked).
    bool due(uint32_t nowMs) const { return !asked_ || nowMs - lastMs_ >= kEveryMs; }
    // ... and the service is not resting after a 429.
    bool mayAsk(uint32_t nowMs) const { return due(nowMs) && (!resting_ || int32_t(nowMs - restUntilMs_) >= 0); }
    void asked(uint32_t nowMs) {
        asked_ = true;
        lastMs_ = nowMs;
    }
    // The service answered 429; `waitSec` is how long it said to wait (0: it did not say).
    void tooMany(uint32_t waitSec, uint32_t nowMs);
    uint32_t restingSec(uint32_t nowMs) const;

private:
    bool asked_ = false;
    uint32_t lastMs_ = 0;
    bool resting_ = false;
    uint32_t restUntilMs_ = 0;
};

// Watches the aircraft near the user, snapshot after snapshot: which routes are
// needed, which aircraft to announce, and the notes waiting to be shown.
class RouteAlertWatch {
public:
    static constexpr double kRadiusKm = 10.0;
    // With the display asleep the data comes rarely, so the circle is wider:
    // an aircraft is caught before it has gone by.
    static constexpr double kRadiusAsleepKm = 15.0;
    static constexpr uint32_t kAsleepEverySec = 2 * 60;   // one download of the aircraft this often, display asleep
    static constexpr uint32_t kRearmMs = 10 * 60 * 1000;  // out of the radius this long: announced again
    static constexpr uint32_t kAskAgainMs = 60 * 1000;    // a route still missing is asked again after this
    static constexpr int kMemory = 32;                     // aircraft followed at once
    static constexpr int kQueue = 8;                       // notes waiting at once

    struct Note {
        AlertIcon icon = AlertIcon::Fly;
        char label[RouteRule::kLabelBytes + 1] = {};
    };
    // Asks for the route of a callsign; called nearest aircraft first.
    using AskFn = void (*)(void* ctx, const char* callsign);

    // Looks at one snapshot. `here` is where the user is, `radiusKm` how close
    // an aircraft must come (kRadiusKm, or kRadiusAsleepKm). Returns true when
    // a note was added.
    bool look(const RouteAlerts& alerts, const Traffic& traffic, RouteCache& routes, const LatLon& here,
              double radiusKm, uint32_t nowMs, AskFn ask, void* ctx);

    bool hasNote() const { return queued_ > 0; }
    const Note& note() const { return queue_[0]; }
    int waiting() const { return queued_; }  // the one on screen included
    void dismiss();                          // the note on screen goes, the next one comes
    void clearNotes() { queued_ = 0; }

private:
    struct Seen {
        uint32_t hex = 0;  // 0: a free slot
        uint32_t lastInsideMs = 0;
        uint32_t askedMs = 0;
        bool asked = false;
        bool announced = false;
    };
    Seen* seen(uint32_t hex, uint32_t nowMs);
    void push(const RouteRule& rule);

    Seen seen_[kMemory];
    Note queue_[kQueue];
    int queued_ = 0;
};

}  // namespace pr
