// What the display driver and the SD card have to tell each other: they share
// one SPI bus, and the display sometimes takes its pins back.
#pragma once

namespace board {

// The bus pins are plain outputs and the display is deselected: wake the card
// and put it in SPI mode, so that the display's traffic means nothing to it.
void sdEarly();
// The SPI bus is about to be freed / is up again.
void sdBusDown();
void sdBusUp();
// Before the power-off sleep: card deselected, and kept so.
void sdBeforeSleep();

}  // namespace board
