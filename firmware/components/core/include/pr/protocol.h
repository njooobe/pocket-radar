// Bluetooth LE protocol between the device and the phone.
// The human-readable specification is protocol/ble-protocol.md: keep the two in step.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "pr/geo.h"
#include "pr/route_alerts.h"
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
    FileBegin = 0x07,
    FileData = 0x08,
    CardAsk = 0x09,
    RouteAlertsSet = 0x0A,
    // device -> phone
    Status = 0x81,
    View = 0x82,
    RouteReq = 0x83,
    Config = 0x84,
    FileState = 0x85,
    CardInfo = 0x86,
    RouteAlerts = 0x87,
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

// RouteAlertsSet (phone -> device) and RouteAlerts (device -> phone): the rules
// of the route alerts, as encodeRouteAlerts() writes them, after the type byte.
constexpr size_t kRouteAlertsMsgMax = 1 + kRouteAlertsMaxBytes;
size_t encodeRouteAlertsMsg(Msg type, const RouteAlerts& a, uint8_t* out);
bool decodeRouteAlertsMsg(const uint8_t* msg, size_t len, Msg type, RouteAlerts& a);

// ---- files for the SD card ----------------------------------------------------
// The phone sends a file in pieces; the device writes it to its folder on the
// card under another name, and gives it its own only when it is complete and
// its checksum matches (see FileReceiver in pr/file_receiver.h).

// CRC-32 as zlib computes it: crc32(0, file) for a whole file, or chained
// piece by piece, each call taking the result of the previous one.
uint32_t crc32(uint32_t crc, const uint8_t* data, size_t len);

constexpr size_t kFileNameField = 16;
// What a file on the card may be called: 1-16 letters, digits, '.', '-', '_',
// not starting with a dot. Nothing can lead out of the device's folder.
bool plainFileName(const char* name);

struct FileBeginMsg {
    char name[kFileNameField + 1] = {};
    uint32_t size = 0;
    uint32_t crc = 0;  // of the whole file, see crc32()
};
constexpr size_t kFileBeginSize = 1 + kFileNameField + 4 + 4;
size_t encodeFileBegin(const FileBeginMsg& f, uint8_t* out);
bool decodeFileBegin(const uint8_t* msg, size_t len, FileBeginMsg& f);

// FileData: type, offset (u32), then the bytes of the file from that offset.
constexpr size_t kFileDataHeader = 5;
size_t encodeFileDataHeader(uint32_t offset, uint8_t* out);  // the bytes go right after it
bool decodeFileData(const uint8_t* msg, size_t len, uint32_t& offset, const uint8_t*& data, size_t& dataLen);

enum class CardAction : uint8_t {
    Info = 0,     // answer with CardInfo
    Cancel = 1,   // stop the file being received and throw away what arrived
    Delete = 2,   // remove the file `name` from the device's folder
    Format = 3,   // erase the whole card and give it a new FAT32 file system
    Eject = 4,    // stop using the card, so that it can be taken out
    Mount = 5,    // look for a card again (after putting one in)
    Install = 6,  // install the firmware waiting on the card (the device restarts)
    // Download onto the card, over the device's own Wi-Fi, what the project's
    // list of files has new (pr/data_list.h). FileState follows each file.
    Download = 7,
};
struct CardAskMsg {
    CardAction action = CardAction::Info;
    char name[kFileNameField + 1] = {};  // for Delete
};
constexpr size_t kCardAskSize = 1 + 1 + kFileNameField;
size_t encodeCardAsk(const CardAskMsg& a, uint8_t* out);
bool decodeCardAsk(const uint8_t* msg, size_t len, CardAskMsg& a);

enum class FileStatus : uint8_t {
    Receiving = 0,    // send from `next`, without going past `written` + `window`
    Resend = 1,       // a piece went missing: go back to `next`
    Done = 2,         // complete, checked and in place on the card
    BadChecksum = 3,  // complete, but not the file announced: thrown away
    NoCard = 4,
    CardFull = 5,
    WriteError = 6,
    BadName = 7,
    Cancelled = 8,
    Busy = 9,         // the card is in use: a firmware being installed, a format
    Unknown = 10,     // no file is being received (pieces came without FileBegin)
    NoAnswer = 11,    // a file the device downloads by itself: the list, or the file, did not come
};
struct FileStateMsg {
    char name[kFileNameField + 1] = {};
    uint32_t size = 0;
    uint32_t next = 0;     // the next byte the device expects
    uint32_t written = 0;  // bytes already on the card
    // How far beyond `written` the phone may send. 0: nothing, the device is
    // downloading this file by itself (CardAction::Download, or its own menu).
    uint32_t window = 0;
    FileStatus status = FileStatus::Receiving;
};
constexpr size_t kFileStateSize = 1 + kFileNameField + 4 * 4 + 1;
size_t encodeFileState(const FileStateMsg& s, uint8_t* out);
bool decodeFileState(const uint8_t* msg, size_t len, FileStateMsg& s);

enum class CardState : uint8_t {
    None = 0,        // no card, or nobody answers on its wires
    Unreadable = 1,  // a card without a FAT32 file system: it can be formatted
    Ready = 2,
    Ejected = 3,     // stopped on request: it can be taken out
};
constexpr uint32_t kCardFreeUnknown = 0xFFFFFFFFu;
constexpr int kCardFilesMax = 10;
struct CardFile {
    char name[kFileNameField + 1] = {};
    uint32_t size = 0;
};
// One of the files this firmware takes from the project's list (pr/data_list.h),
// and the one the card has: enough for the phone to tell, with the list, whether
// there is a newer one to bring, and in which format.
constexpr int kCardDataMax = 6;
struct CardData {
    char name[kFileNameField + 1] = {};
    uint16_t format = 0;    // the format of it this firmware reads
    uint32_t size = 0;      // of the file on the card, 0 when there is none
    uint32_t crc = 0;       // its CRC-32...
    bool crcKnown = false;  // ... when the device knows it: it put the file there itself
};
struct CardInfoMsg {
    CardState state = CardState::None;
    uint32_t sizeMb = 0;
    uint32_t freeMb = kCardFreeUnknown;
    char firmware[kFileNameField + 1] = {};  // version of the firmware waiting on the card, "" none
    uint8_t fileCount = 0;                   // files in the device's folder (the first kCardFilesMax)
    CardFile files[kCardFilesMax];
    uint8_t dataCount = 0;                   // after the files: the ones this firmware downloads
    CardData data[kCardDataMax];
};
constexpr size_t kCardInfoBase = 1 + 1 + 4 + 4 + kFileNameField + 1;
constexpr size_t kCardFileSize = kFileNameField + 4;
constexpr size_t kCardDataSize = kFileNameField + 2 + 4 + 4 + 1;
constexpr size_t kCardInfoMax = kCardInfoBase + kCardFilesMax * kCardFileSize + 1 + kCardDataMax * kCardDataSize;
size_t encodeCardInfo(const CardInfoMsg& c, uint8_t* out);  // at most kCardInfoMax
bool decodeCardInfo(const uint8_t* msg, size_t len, CardInfoMsg& c);

}  // namespace proto
}  // namespace pr
