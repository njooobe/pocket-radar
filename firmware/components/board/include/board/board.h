// Everything that touches the hardware of this particular board: display,
// backlight, keys, battery, power. Porting to another board means rewriting
// this component (and its Kconfig) only.
#pragma once

#include <cstdint>

#include "freertos/FreeRTOS.h"
#include "pr/keys.h"

namespace board {

// ---- display ---------------------------------------------------------------

// Panel quirks that differ between otherwise identical ST7735 modules.
struct LcdConfig {
    bool bgr = false;     // red and blue swapped
    bool invert = false;  // colours inverted
    bool flip = false;    // rotated by 180 degrees
    int8_t offsetX = 0;   // image shifted by a few pixels
    int8_t offsetY = 0;
};

// What the panel's controller answered when it was asked about itself at
// start-up. It tells a panel that is wired and powered from one that is not
// reached, without anybody looking at it. The backlight is a separate circuit:
// a panel can answer and still be dark.
struct LcdProbe {
    bool answers = false;     // something drives the data line when we ask
    bool obeys = false;       // ... and it woke up when told to
    uint8_t id[3] = {};       // identification bytes (ST7735S: 7C 89 F0)
    uint8_t powerBefore = 0;  // power mode byte after the reset (08 expected)
    uint8_t powerAfter = 0;   // and after the wake-up command (98 expected)
    uint8_t idleHigh = 0;     // the same byte read with the line pulled up...
    uint8_t idleLow = 0;      // ...and down: they differ when nobody drives it
    // The A0 line tells commands from their parameters. Tested by writing an
    // unusual orientation byte and reading it back.
    bool dataLine = false;
    uint8_t dataEcho = 0;     // what came back (48 expected)
    // After the initialisation sent through the SPI driver, at full speed:
    bool spiOk = false;       // the panel holds what was written
    uint8_t spiPower = 0;     // power mode (9C expected: awake, display on)
    uint8_t spiMadctl = 0;    // orientation byte
    uint8_t spiColmod = 0;    // pixel format (05 expected)
};

LcdConfig lcdDefaults();          // from menuconfig
void displayInit(const LcdConfig& cfg);
// Resets the panel, asks it again and initialises it again: after fixing a
// wire, or when the panel lost power. Only from the task that draws.
void displayReinit();
const LcdProbe& displayProbe();   // from the latest displayInit or displayReinit
void displayApply(const LcdConfig& cfg);  // change the quirks at runtime

// The panel as it is right now, read without resetting it: its state and a
// few pixels taken back from its own memory. When these match what was sent
// and the glass still shows something else, the fault is not in the data.
struct LcdPeek {
    static constexpr int kPixels = 5;
    uint8_t power = 0, madctl = 0, colmod = 0;
    uint8_t x[kPixels] = {}, y[kPixels] = {};
    uint16_t sent[kPixels] = {};     // the pixel in the frame, RGB565
    uint8_t raw[kPixels][5] = {};    // what the panel returned: a filler byte, then red, green, blue
};
void displayPeek(const uint16_t* frame);  // only from the task that draws
const LcdPeek& displayPeekResult();
// Sends a full 128x160 RGB565 frame (native byte order).
void displayPush(const uint16_t* frame);
void displaySleep();              // panel off, lowest consumption
void displayWake();
// Colour bars and a one-pixel frame, to check colour order and offsets.
void displayTestPattern(uint16_t* frame);

// ---- backlight -------------------------------------------------------------

void backlightInit();
void backlightSet(uint8_t percent);
void backlightOffForSleep();  // before deep sleep: light off and pin held

// ---- keys ------------------------------------------------------------------

using Input = pr::KeyEvent;  // left, OK, right, OK held, both side keys, OK held to power off

void buttonsInit();
// Waits up to `wait` for the next key event.
bool buttonsRead(Input& out, TickType_t wait);
// Queues an event as if a key had been pressed (debug console, tests).
void buttonsInject(Input in);
// For the wiring check from the console. `index`: 0 left, 1 centre, 2 right.
int buttonPin(int index);
bool buttonRawDown(int index);      // the line reads low right now
int buttonLineState(int index);     // 0 free, -1 held low, +1 held high

// ---- SD card ---------------------------------------------------------------
// The slot on the back of the display module, on the display's own SPI bus.
// A card formatted FAT32 appears under kSdRoot.

constexpr char kSdRoot[] = "/sd";

enum class SdState : uint8_t {
    NoCard,      // nothing answers: no card, or its four wires are not connected
    Unreadable,  // a card answers but holds no FAT32 file system
    Mounted,
};

struct SdInfo {
    SdState state = SdState::NoCard;
    bool ejected = false;      // unmounted on request: the card may be taken out
    bool answered = false;     // a card answered on the wires when the device started
    uint8_t firstAnswer = 0;   // what came back then (01 from a card, FF from nobody)
    uint32_t sizeMb = 0;
    char name[8] = {};         // product name written in the card
    int error = 0;             // why the latest attempt failed (esp_err_t)
    uint32_t mounts = 0;       // times the card was mounted since the start
};

// Mounts the card and keeps it mounted from now on. Only from the task that
// draws, like sdUnmount(): the display shares the bus.
bool sdMount();
void sdUnmount();
SdInfo sdInfo();
// Called just before the card goes away (from the task that draws): close the files.
void sdOnUnmount(void (*hook)());
// Any other task brackets its work on the card with these two: sdUse() returns
// false when no card is mounted, and the card stays until sdDone().
bool sdUse();
void sdDone();
bool sdFreeMb(uint32_t& freeMb);  // slow on a large card: it reads the whole allocation table
// For telling a card's troubles apart: the clock the next mount asks for (0 =
// the configured one; not stored), and the one the mounted card is driven at.
void sdSetSpeedKhz(int khz);
int sdSpeedKhz();
// Erases everything on the card and gives it a new FAT32 file system, then
// keeps it mounted. Works on a card that could not be read or was ejected, too.
// Takes a few seconds on a 4 GB card, more on larger ones. Only from the task
// that draws.
bool sdFormat();

// ---- battery ---------------------------------------------------------------

void batteryInit();
// 0..100, or -1 when no battery input is configured.
int batteryPercent();
int batteryMillivolts();

// ---- power -----------------------------------------------------------------

// The first thing to call: takes over the pin that keeps the power on once
// the OK key has been let go (the switch in hardware/wiring.md). It may not
// return: a device that was switched off while USB fed the board wakes now
// and then to see whether it still does, and goes back to sleep from here.
void powerStart();
// From here on the processor runs fast only while there is work, and idles
// slowly. Sleeping between one thing and the next is a separate permission,
// because it stops the USB port: powerAllowSleep().
void powerSaveInit();
void powerAllowSleep(bool allow);
// Turns everything off and cuts the power; the OK key switches on again. With
// USB feeding the board, or without the switch's circuit, it sleeps until the
// key is pressed instead. Does not return.
[[noreturn]] void powerOff();

// ---- speaker: a digital (I2S) amplifier ------------------------------------------
constexpr int kSpeakerRate = 16000;  // samples per second, one channel, 16 bits
bool speakerFitted();                // configured in the build (its presence cannot be felt)
// Between start and stop the amplifier is on and the chip does not sleep.
bool speakerStart();
void speakerWrite(const int16_t* samples, size_t count);  // returns when they are queued
void speakerStop();

}  // namespace board
