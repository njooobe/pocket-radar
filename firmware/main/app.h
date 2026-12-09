// Shared state of the application and the interfaces between its modules.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>

#include "board/board.h"
#include "pr/data_list.h"
#include "pr/basemap.h"
#include "pr/protocol.h"
#include "pr/relief.h"
#include "pr/settings.h"
#include "pr/traffic.h"
#include "pr/ui.h"
#include "storage/storage.h"

namespace app {

// What the task that draws is asked to do with the SD card. It does it because
// the card shares the display's bus (see board::sdMount).
enum class CardRequest : uint8_t {
    None,
    Look,    // mount it if it is not, and look at its files again (a new map, a new firmware)
    Eject,   // stop using it, so that it can be taken out
    Format,  // erase it and give it a new FAT32 file system
};

// Everything the tasks share. Take `mutex` before touching any other member.
struct State {
    std::mutex mutex;
    pr::Settings settings;
    pr::Traffic traffic;
    pr::RouteCache routes;
    pr::RouteAlerts routeAlerts;                  // the rules of the route alerts, from the app
    pr::Basemap basemap;
    std::unique_ptr<pr::Ui> ui;

    storage::WifiEntry wifi[storage::kMaxWifi];
    int wifiCount = 0;

    bool hasData = false;
    uint32_t lastDataMs = 0;                      // when the latest snapshot arrived
    pr::LinkKind dataLink = pr::LinkKind::None;   // who delivered it

    uint16_t* frame = nullptr;                    // what is on the display
    bool testPattern = false;                     // show the panel test image instead of the interface
    board::LcdConfig lcd;                         // panel adjustments in use
    bool lcdChanged = false;                      // the display task must apply `lcd`
    bool lcdReinit = false;                       // ... or reset the panel and ask it again
    bool lcdPeek = false;                         // ... or read its state and a few pixels back

    uint32_t drawLastUs = 0, drawMaxUs = 0;       // how long drawing a frame took: the latest, the longest since asked

    bool mapOnCard = false;                       // the map in use is the one on the SD card
    pr::AircraftInfo aircraft;                    // the tables read from the card, when it has them
    pr::Relief relief;                            // the shape of the land, read from the card as the map needs it
    CardRequest cardRequest = CardRequest::None;
    bool cardFormatted = false;                   // the latest format went well (for whoever asked)
};

State& state();
uint32_t nowMs();
const char* version();

// Stores the settings a little later, so that a burst of changes costs one
// write, and shows them to the app at once: it must never edit an old copy.
void settingsTouched();
// Stores them now if a change is waiting (before a restart). Call with the mutex held.
void settingsFlush();
// Applies the Wi-Fi list in State to the radio and to flash.
void wifiListChanged();
// Applies settings changed from outside the interface (console, phone).
void settingsApplied();
// Stores the rules of the route alerts (State::routeAlerts). Call with the mutex held.
void routeAlertsSave();

// ---- sources.cpp: where the aircraft come from --------------------------------
void sourcesInit();
void sourcesViewChanged();                 // fetch again now
void sourcesRequestRoute(const char* callsign);
void sourcesRequestAlertRoute(const char* callsign);  // for the route alerts: paced, and dropped when too many wait
bool sourcesWantPhoneTraffic();            // true when the phone has to provide the data
pr::LinkKind sourcesLink();                // for the status bar

// ---- ble.cpp: the phone -------------------------------------------------------
void bleInit();
bool blePhoneReady();                      // connected, paired and talking our protocol
uint32_t blePasskey();                     // non-zero while a pairing code must be shown
void bleSendView();                        // tell the phone what to send
void bleSendConfig();                      // tell the phone the settings, after a change
void bleRequestRoute(const char* callsign);
void bleForgetPhones();
void blePause(bool paused);                // radio silence, to tell its effect on the Wi-Fi
bool bleResting();                         // Bluetooth is off because nobody needs the phone
void bleIdlePace(int ms);                  // how often the phone is heard while it only stands by
int bleLinkPaceMs();                       // the pace of the link in use (0: no phone)
bool bleRadio(int& rateMbit, int& packetBytes);  // how the radio carries what the phone sends (false: no phone)
int blePhoneRssi();                        // how strongly the phone is heard, dBm (0: no phone)
uint32_t bleLastTrafficMs();
void bleTraffic(uint32_t& packets, uint32_t& bytes);  // received from the phone since the start
void bleFileState();                       // tell the phone how the file it sends is doing
void bleCardInfo();                        // tell the phone what is on the card
void bleDataState();                       // tell the phone how the file the device downloads by itself is doing

// ---- journal.cpp: the latest warnings, kept in memory ---------------------------
void journalInit();                        // first thing at start: hooks the log
void journalPrint();                       // for the console
// For whoever copies the journal elsewhere: the entries from `cursor` on, one
// per call, as text with their time. `cursor` starts at 0 and is moved forward.
bool journalNext(uint32_t& cursor, char* line, size_t cap);
bool journalPending(uint32_t cursor);

// ---- card.cpp: what lives on the SD card ----------------------------------------
constexpr char kCardFolder[] = "pocket-radar";
void cardInit();                           // mounts the card, starts copying the journal to it
// Removes the files that transfers cut short left half written (the device
// switched off, the card ejected halfway). Only right after the device has
// mounted the card, from the task that draws, before anything can write to it:
// on a card mounted for a while, a file ending in .part is one being written.
void cardSweep();
pr::MapSource* cardMapOpen();              // the map on the card, or nullptr (no card, no file)
bool cardMapFailed();                      // the map on the card stopped answering
void cardMapStats(uint32_t& sizeBytes, uint32_t& reads, uint32_t& inMemory);
// The relief (pr/relief.h), which the map shades its land with: its file on
// the card, or nullptr. It is let go whenever the map on the card is.
pr::MapSource* cardReliefOpen();
bool cardReliefFailed();                   // the relief on the card stopped answering
void cardReliefStats(uint32_t& sizeBytes, uint32_t& reads, uint32_t& inMemory);
// The aircraft tables (pr/aircraft_info.h): read whole from the card into
// memory when the card has come, or one of its files has changed, since they
// were last read. Without a card what was read stays. With the state mutex
// held, since the interface reads `info` under it.
void cardAircraftLook(pr::AircraftInfo& info);
uint32_t cardAircraftBytes();              // how much of them is in memory: 0 for none
// Downloads `url` into the card's folder as `name`, replacing the file only when
// all of it arrived (and, if given, its CRC-32 in hexadecimal matches). Prints
// progress: for the console.
bool cardFetch(const char* url, const char* name, const char* expectedCrcHex);
// The files of the project's list (pr/data_list.h, at pr::kDataListUrl), in the
// background: the screens follow it with dataState().
// Reads the list and says whether the card lacks something. False when that, or
// a download, is already going on.
bool dataCheckStart();
// Reads the list and downloads into the card's folder what it lacks, the same
// way as cardFetch. False when something else is going on: that counts as a
// download that failed.
bool dataGetStart();
struct DataDownload {
    pr::DataNews news = pr::DataNews::Unknown;  // what the list said of the card's files
    uint32_t newBytes = 0;         // how much there is to download
    bool active = false;           // a file is coming to the card over Wi-Fi (from the list, or one the console asked for)
    uint32_t done = 0, total = 0;  // bytes of that file; total 0 when not known yet
    pr::DataFile file = pr::DataFile::Map;  // from the list: which file...
    uint8_t fileNo = 0, fileCount = 0;      // ... the first, the second, of how many (0: not from the list)
    uint8_t ended = 0;             // downloads of the list's files that ended since the start...
    bool ok = false;               // ... and how the latest one went
};
DataDownload dataState();
// The file of the list being downloaded, or the last one, as the phone is told
// of it (no window: it sends nothing). False before the first.
bool dataFileReport(pr::proto::FileStateMsg& out);
// A file was put on the card whole, with this checksum: written down (data.txt).
void dataRemember(const char* name, uint32_t size, uint32_t crc);
// What is on the card changed: fills the files this firmware downloads into the
// card's description, and weighs again what the list said. From the task that
// does the phone's card work.
void dataCardChanged(pr::proto::CardInfoMsg& info);
bool cardRemove(const char* name);
void cardLogNow();                         // writes the waiting warnings to the card now (before a restart)
void cardList();                           // for the console
// Writes `kb` kilobytes of known bytes to a file on the card, as a download
// does but with no network, reads them back, compares and removes the file.
// Says where it went wrong. For the console.
void cardTest(uint32_t kb);
void cardPrintLog(int lines);
bool cardSwapIn(const char* part, const char* file);  // a finished file in place of the old one (whole paths)
// Asks the task that draws to do something with the card (with the state mutex
// held). Looking again never replaces an eject or a format: they look anyway.
void askCard(CardRequest request);
// The same, taking the mutex, then waiting up to `waitMs` for it to be done.
// True when done (or not waited for).
bool cardRequest(CardRequest request, uint32_t waitMs);

// ---- card_files.cpp: the SD card from the phone -----------------------------------
void cardFilesInit();
// From Bluetooth: a file announced, a piece of it, a question about the card.
void cardFileBegin(const pr::proto::FileBeginMsg& f);
void cardFileData(uint32_t offset, const uint8_t* data, size_t len);
void cardAsk(const pr::proto::CardAskMsg& a);
// For Bluetooth: what to tell the phone.
bool cardFileReport(pr::proto::FileStateMsg& out);
void cardInfoGet(pr::proto::CardInfoMsg& out);
void cardInfoChanged();                    // the card was mounted, ejected or formatted: the phone hears about it
bool cardFilesReceiving();                 // pieces of a file are coming: the link should be quick
void cardFilesUnmounting();                // from the unmount hook: closes the file being written
bool cardFilesStop();                      // before a format or an eject: the file arriving goes. True when none is open
struct CardTransfer {
    bool active = false;                   // a file is being received
    bool quiet = false;                    // ... but no piece came for a while (the phone left)
    char name[pr::proto::kFileNameField + 1] = {};
    uint32_t size = 0, written = 0, bytesPerSec = 0;
};
CardTransfer cardFilesProgress();          // for the screen and the console

// ---- update.cpp: a new firmware from the card -----------------------------------
// True when pocket-radar/firmware.bin is a Pocket Radar firmware other than the one running.
bool updateAvailable(char* version, size_t cap);
void updateLook();                         // looks at the card again (it reads a file: not at every frame)
const char* updateWaiting();               // what the last look found: its version, or ""
bool updateStart();                        // installs it in the background, then restarts
int updatePercent();                       // -1 nothing running, 0..100 installing, -2 it failed
void updateConfirm();                      // this start went well: keep the firmware that is running
void updatePrint();                        // for the console: which copy is running, what went wrong last time

// ---- sound.cpp: the speaker -----------------------------------------------------
enum class Chime : uint8_t { Start, Overhead, Emergency, Preview };
void soundInit();
void soundPlay(Chime chime);               // returns at once; silent when the volume is 0 or there is no amplifier
bool soundFitted();                        // an amplifier is configured

// ---- power.cpp: sleeping, and how much of the time it happens -------------------
void powerInit();                          // last thing at start
void powerPrint(bool raw);                 // for the console
void powerTest(int seconds);               // sleep for a while even with a computer on the USB port
void powerTasks(int seconds);              // for the console: who worked in the next seconds
void powerStacks();                        // for the console: how much stack each task has never needed
void powerHoldFast(bool hold);             // for tests: keep the processor at full speed

// ---- console.cpp: commands over USB -------------------------------------------
void consoleInit();

}  // namespace app
