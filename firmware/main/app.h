// Shared state of the application and the interfaces between its modules.
#pragma once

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
uint32_t bleLastTrafficMs();
void bleTraffic(uint32_t& packets, uint32_t& bytes);  // received from the phone since the start

// ---- journal.cpp: the latest warnings, kept in memory ---------------------------
void journalInit();                        // first thing at start: hooks the log
void journalPrint();                       // for the console

// ---- console.cpp: commands over USB -------------------------------------------
void consoleInit();

}  // namespace app
