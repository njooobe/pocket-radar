// What the display driver and the SD card have to tell each other: they share
// one SPI bus, and the display sometimes takes its pins back.
#pragma once

#include "sdkconfig.h"

namespace board {

// Whether the card is on the display's clock and data wires, or on its own.
#if defined(CONFIG_PR_SD_ENABLE) && CONFIG_PR_SD_PIN_SCK >= 0 && CONFIG_PR_SD_PIN_MOSI >= 0
constexpr bool kSdOwnWires = true;
#else
constexpr bool kSdOwnWires = false;
#endif

// The bus pins are plain outputs and the display is deselected: wake the card
// and put it in SPI mode, so that the display's traffic means nothing to it.
void sdEarly();
// The SPI bus is about to be freed / is up again.
void sdBusDown();
void sdBusUp();
// Before the power-off sleep: card deselected, and kept so.
void sdBeforeSleep();

}  // namespace board
