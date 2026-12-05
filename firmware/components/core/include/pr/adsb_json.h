// Parsers for the JSON returned by the open ADS-B services.
// They scan the text in place and never build a document tree, so a 200 KB
// answer costs no extra memory.
#pragma once

#include <cstddef>
#include <cstdint>

#include "pr/traffic.h"

namespace pr {

// Called once per aircraft that has a position. `ageSec` is the age of that position.
using AircraftFn = void (*)(void* ctx, const Aircraft& aircraft, float ageSec);

// Parses a readsb-style answer (adsb.lol, adsb.fi, airplanes.live: {"ac":[...]}).
// Returns the number of aircraft delivered, or -1 if the text is not valid.
int parseAircraftJson(const char* text, size_t len, AircraftFn fn, void* ctx);

// Parses an adsbdb.com /v0/callsign answer. `out.callsign` must already be set.
// Sets out.state to Known or NotFound. Returns false if the text is not valid JSON.
bool parseRouteJson(const char* text, size_t len, Route& out);

// Minimal pull parser, exposed for the tests and for future data sources.
class JsonCursor {
public:
    JsonCursor(const char* text, size_t len) : p_(text), end_(text + len) {}

    bool ok() const { return ok_; }
    // Structure. Each returns false (and marks the cursor failed) on a mismatch.
    bool beginObject();
    bool beginArray();
    // Iteration: true while another member/element follows.
    bool nextKey(char* key, size_t cap);  // inside an object: reads `"key":`
    bool nextElement();                   // inside an array
    // Values.
    bool isString();
    bool isNumber();
    bool isObject();
    bool isArray();
    bool readString(char* out, size_t cap);  // truncates; handles escapes
    bool readNumber(double& out);
    bool skipValue();

private:
    void ws();
    bool fail();
    bool closeOrComma(char close);

    const char* p_;
    const char* end_;
    bool ok_ = true;
    bool first_ = true;  // no element consumed yet in the current container
};

}  // namespace pr
