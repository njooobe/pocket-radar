// Bluetooth LE protocol between the device and the phone.
// The human-readable specification is protocol/ble-protocol.md: keep the two in step.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "pr/geo.h"
#include "pr/traffic.h"

namespace pr {
namespace proto {

constexpr uint8_t kVersion = 1;

// 128-bit UUIDs, as text. Service, phone->device (write), device->phone (notify).
constexpr char kServiceUuid[] = "7a1e0001-5c1d-4e8a-9b6f-2d3c4b5a6978";
constexpr char kRxUuid[] = "7a1e0002-5c1d-4e8a-9b6f-2d3c4b5a6978";
constexpr char kTxUuid[] = "7a1e0003-5c1d-4e8a-9b6f-2d3c4b5a6978";

enum class Msg : uint8_t {
    // phone -> device
    Hello = 0x01,
    Traffic = 0x02,
    Route = 0x03,
    ConfigSet = 0x04,
    ConfigGet = 0x05,
    Location = 0x06,
    // device -> phone
    Status = 0x81,
    View = 0x82,
    RouteReq = 0x83,
    Config = 0x84,
};

// ---- packet layer: one byte of flags, then a slice of the message ----------
constexpr uint8_t kFirst = 0x01;
constexpr uint8_t kLast = 0x02;

// Splits a message into packets of at most `maxPacket` bytes (ATT MTU - 3).
class Fragmenter {
public:
    Fragmenter(const uint8_t* msg, size_t len, size_t maxPacket);
    // Writes the next packet into `out` (at least maxPacket bytes). Returns its size, 0 when done.
    size_t next(uint8_t* out);

private:
    const uint8_t* msg_;
    size_t len_, max_, pos_ = 0;
    bool done_ = false;
};

// Rebuilds messages from packets. A packet with kFirst always restarts the
// message, so a lost connection can never leave the stream out of step.
class Reassembler {
public:
    static constexpr size_t kMaxMessage = 8192;
    // Returns true when a complete message is ready in message().
    bool push(const uint8_t* packet, size_t len);
    const std::vector<uint8_t>& message() const { return buf_; }
    void reset();

private:
    std::vector<uint8_t> buf_;
    bool active_ = false;
};

// ---- messages ---------------------------------------------------------------
// Every encoder writes the type byte first and returns the total size.

constexpr size_t kTrafficRecordSize = 44;
constexpr uint8_t kTrafficFirst = 0x01;  // first chunk of a snapshot
constexpr uint8_t kTrafficLast = 0x02;   // last chunk of a snapshot

void encodeTrafficRecord(const Aircraft& a, float ageSec, uint8_t* out);
void decodeTrafficRecord(const uint8_t* in, Aircraft& a, float& ageSec);
// Header of a Traffic message: type, flags, count. Records follow.
constexpr size_t kTrafficHeaderSize = 3;

struct Hello {
    uint8_t version = 0;
    uint32_t unixTime = 0;
    int16_t tzOffsetMin = 0;
};
size_t encodeHello(const Hello& h, uint8_t* out);
bool decodeHello(const uint8_t* msg, size_t len, Hello& h);

struct StatusMsg {
    uint8_t version = kVersion;
    uint8_t fw[3] = {0, 0, 0};
    uint8_t battery = 255;  // percent, 255 = unknown
    uint8_t flags = 0;      // kStatus* bits
};
constexpr uint8_t kStatusWifiUp = 0x01;
constexpr uint8_t kStatusCharging = 0x02;
constexpr uint8_t kStatusMapOk = 0x04;
constexpr uint8_t kStatusCard = 0x08;         // an SD card is in and readable
constexpr uint8_t kStatusMapOnCard = 0x10;    // the map in use is the detailed one on the card
constexpr uint8_t kStatusUpdateWaiting = 0x20;  // a new firmware is on the card, ready to install
constexpr uint8_t kStatusSpeaker = 0x40;      // this firmware can make sounds
// Sent just before the device closes the link because nobody needs the phone:
// the app can then say "resting" instead of looking for a device that left.
constexpr uint8_t kStatusResting = 0x80;
size_t encodeStatus(const StatusMsg& s, uint8_t* out);
bool decodeStatus(const uint8_t* msg, size_t len, StatusMsg& s);

struct ViewMsg {
    LatLon center;
    uint16_t radiusNm = 0;
    uint8_t refreshSec = 8;
    uint8_t flags = 0;  // kView* bits
};
constexpr uint8_t kViewWantTraffic = 0x01;  // the phone should send traffic
constexpr uint8_t kViewFollowPhone = 0x02;  // the centre follows the phone position
size_t encodeView(const ViewMsg& v, uint8_t* out);
bool decodeView(const uint8_t* msg, size_t len, ViewMsg& v);

size_t encodeRouteReq(const char* callsign, uint8_t* out);
bool decodeRouteReq(const uint8_t* msg, size_t len, char callsign[9]);

constexpr size_t kRouteMsgBase = 1 + 1 + 8 + 4 + 4 + 16 + 16 + 16;  // without the airports' coordinates
constexpr size_t kRouteMsgSize = kRouteMsgBase + 4 * 4;
size_t encodeRoute(const Route& r, uint8_t* out);
bool decodeRoute(const uint8_t* msg, size_t len, Route& r);

size_t encodeLocation(const LatLon& p, uint8_t* out);
bool decodeLocation(const uint8_t* msg, size_t len, LatLon& p);

}  // namespace proto
}  // namespace pr
