// Shared state of the application and the interfaces between its modules.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>

#include "board/board.h"
#include "pr/basemap.h"
#include "pr/settings.h"
#include "pr/traffic.h"
#include "pr/ui.h"
#include "storage/storage.h"

namespace app {

// Everything the tasks share. Take `mutex` before touching any other member.
struct State {
    std::mutex mutex;
    pr::Settings settings;
    pr::Traffic traffic;
    pr::RouteCache routes;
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
    uint8_t cardAction = 0;                       // from the console: 1 mount the card, 2 unmount it
};

State& state();
uint32_t nowMs();
const char* version();

// Stores the settings a little later, so that a burst of changes costs one write.
void settingsTouched();
// Stores them now if a change is waiting (before a restart). Call with the mutex held.
void settingsFlush();
// Applies the Wi-Fi list in State to the radio and to flash.
void wifiListChanged();
// Applies settings changed from outside the interface (console, phone).
void settingsApplied();

// ---- sources.cpp: where the aircraft come from --------------------------------
void sourcesInit();
void sourcesViewChanged();                 // fetch again now
void sourcesRequestRoute(const char* callsign);
bool sourcesWantPhoneTraffic();            // true when the phone has to provide the data
pr::LinkKind sourcesLink();                // for the status bar

// ---- ble.cpp: the phone -------------------------------------------------------
void bleInit();
bool blePhoneReady();                      // connected, paired and talking our protocol
uint32_t blePasskey();                     // non-zero while a pairing code must be shown
void bleSendView();                        // tell the phone what to send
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
pr::MapSource* cardMapOpen();              // the map on the card, or nullptr (no card, no file)
bool cardMapFailed();                      // the map on the card stopped answering
void cardMapStats(uint32_t& sizeBytes, uint32_t& reads, uint32_t& inMemory);
// Downloads `url` into the card's folder as `name`, replacing the file only when
// all of it arrived (and, if given, its CRC-32 in hexadecimal matches). Prints
// progress: for the console.
bool cardFetch(const char* url, const char* name, const char* expectedCrcHex);
bool cardRemove(const char* name);
void cardLogNow();                         // writes the waiting warnings to the card now (before a restart)
void cardList();                           // for the console
void cardPrintLog(int lines);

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
void powerHoldFast(bool hold);             // for tests: keep the processor at full speed

// ---- console.cpp: commands over USB -------------------------------------------
void consoleInit();

}  // namespace app
