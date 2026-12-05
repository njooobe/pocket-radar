// Everything that touches the hardware of this particular board: display,
// backlight, keys, battery, power. Porting to another board means rewriting
// this component (and its Kconfig) only.
#pragma once

#include <cstdint>

#include "freertos/FreeRTOS.h"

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

LcdConfig lcdDefaults();          // from menuconfig
void displayInit(const LcdConfig& cfg);
void displayApply(const LcdConfig& cfg);  // change the quirks at runtime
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

enum class Input : uint8_t {
    Left,
    Ok,
    Right,
    OkLong,     // OK held for half a second
    PowerHold,  // OK held for three seconds
};

void buttonsInit();
// Waits up to `wait` for the next key event.
bool buttonsRead(Input& out, TickType_t wait);
// Queues an event as if a key had been pressed (debug console, tests).
void buttonsInject(Input in);

// ---- battery ---------------------------------------------------------------

void batteryInit();
// 0..100, or -1 when no battery input is configured.
int batteryPercent();
int batteryMillivolts();

// ---- power -----------------------------------------------------------------

// Turns everything off and sleeps until the OK key is pressed. Does not return.
[[noreturn]] void powerOff();

}  // namespace board
