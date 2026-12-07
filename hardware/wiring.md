# Wiring

**English** · [Italiano](wiring.it.md)

Board: ESP32-S3 with 16 MB of flash and 8 MB of PSRAM (N16R8 module).
Display: 1.8" 128×160 SPI TFT "v1.1" (ST7735S controller), with the SD slot on
the back.

The numbers are the ESP32-S3's GPIOs. All of them can be changed without
touching the code: `idf.py menuconfig` → *Pocket Radar: board*.

## Display

| Display pin | ESP32-S3 | Notes |
|---|---|---|
| VCC | 3V3 | see below |
| GND | GND | |
| CS | GPIO 10 | |
| RESET | GPIO 8 | |
| A0 (or DC) | GPIO 9 | |
| SDA | GPIO 11 | |
| SCK | GPIO 12 | |
| LED | GPIO 7, through a transistor | the backlight: see below |

**VCC goes to 3V3.** The module has its own regulator and would
also take 5 V on VCC, but on many ESP32-S3 boards the 5V pin does not bring out
the USB voltage (it needs a solder bridge, often marked IN-OUT): the controller
stays half powered through the signal wires, answers commands, and the picture
comes out **washed out, almost white**. At 3V3 it always works. If only one
3V3 pin of the board gives voltage (it happened), join the wires that need it
(VCC and the backlight's transistor) in one row of the breadboard.

Short wires (under 15 cm). The SPI clock is 10 MHz, suited to the flying wires
of a breadboard; it is changed in menuconfig.

### The backlight

The backlight is two white LEDs fed by the LED pin: about 40 mA, more than a
pin can give. Straight on GPIO 7 the pin works at its limit (at its usual
strength it gives about 20 mA, and its voltage sags) and the light comes out
dimmer. So a PNP transistor feeds the LED pin from 3V3, and GPIO 7 only drives
the transistor, with about 2.5 mA; the firmware's PWM signal on GPIO 7 sets the
brightness:

- **emitter** (E) on 3V3;
- **collector** (C) on the display's LED pin;
- **base** (B) on GPIO 7 through **1 kΩ**;
- **10 kΩ** between base and 3V3: the light stays off while the pin is not
  driven (at power-on, during a restart, while the firmware is being written).

```text
  BC557: flat face towards you, legs down
        _________
       |  BC557  |
       |_________|
         |  |  |
         C  B  E
         |  |  |
         |  |  +-------------+------ 3V3
         |  |                |
         |  +-----[10 kΩ]----+
         |  |
         |  +-----[1 kΩ]------------ GPIO 7
         |
         +-------------------------- display's LED pin
```

The 10 kΩ can be soldered straight across the B and E legs, which sit side by
side; heat-shrink tubing over the legs, and three wires come out. To tell the
legs apart with a multimeter on diode test: black probe on the middle one, red
on each of the other two: about 0.6–0.7 V both times.

Here 3V3 is the 3.3 V that also powers the board and the display's VCC: never
the battery and never 5 V. With more than 3.3 V on the emitter GPIO 7 can no
longer switch the light off, and the LEDs would draw more than their 80 mA
maximum.

The transistor turns the signal upside down (pin low, light on). The firmware
knows it from *Backlight on when the pin is low* (menuconfig, *Pocket Radar:
board*), on by default: built without it, the brightness works backwards and
the light comes on when it should rest.

The BC557 keeps about 0.1 V for itself at full light; a BC327 is the same. A
P-channel MOSFET whose gate opens fully at 3.3 V (for example the AO3401),
wired the same way, keeps a few millivolts: a little more light at full
brightness. Source in place of the emitter, gate in place of the base, drain in
place of the collector.

To check that the transistor is fully on: with *Screen* at 100%, a multimeter
between emitter and collector reads about 0.1 V. Half a volt or more means it
is not: check that the resistor on the base is the 1 kΩ.

## Keys

Three normally open push buttons, each between its GPIO and GND. The pull-up
resistors are the internal ones: nothing else is needed.

| Key | ESP32-S3 |
|---|---|
| ◀ left | GPIO 15 |
| ● middle | GPIO 5 |
| ▶ right | GPIO 6 |

The middle key also wakes the device when it is switched off.

To check the wires: `tools/dev/radarctl.py buttons 20` gives the state of
each line and counts the contacts it sees while you press. The left key used
to be on GPIO 4, next to the others: on the board in use that pin of the header
does not reach the chip (like one of the two 3V3 pins), so it moved to 15.

## SD card

The slot is on the back of the display and has its own four pins, on the short
side opposite the display's (they have to be soldered). Two wires go to the
same GPIOs as the display, two are its own:

| Display pin | ESP32-S3 | Notes |
|---|---|---|
| SD_SCK | GPIO 12 | together with SCK |
| SD_MOSI | GPIO 11 | together with SDA |
| SD_MISO | GPIO 13 | |
| SD_CS | GPIO 14 | |

The card must be formatted **FAT32** (those up to 32 GB already are; exFAT is
not read). The device works just as well without it: the card holds the
extras, all in the `pocket-radar/` folder (see
[docs/sd-card.md](../docs/sd-card.md)).

To check: `tools/dev/radarctl.py sd` tells whether the card answers, how big it
is and where the map in use comes from. If it says `none (… FF …)` nobody talks
on the SD_MISO wire: check the four wires. `01` means the card is there and
answered.

## Speaker (optional)

The ESP32-S3 has no analog audio output: it needs a small **I2S digital**
amplifier. The most common is the **MAX98357A** (a 3 W board with seven pins),
with a **4 or 8 Ω, 1–3 W** speaker (a 28 or 40 mm one is fine). Analog
amplifiers such as the PAM8403 will not do: they want a signal this board does
not produce.

| MAX98357A pin | ESP32-S3 | Notes |
|---|---|---|
| VIN | 3V3 | works from 2.5 to 5.5 V: at 5 V it is louder, at 3.3 V it is enough for the alerts |
| GND | GND | |
| BCLK | GPIO 16 | |
| LRC | GPIO 17 | |
| DIN | GPIO 18 | |
| SD | GPIO 21 | switches the amplifier off between sounds; without this wire it stays always on (2 mA) |
| GAIN | free | 9 dB; to GND 12 dB, to VIN 6 dB |

The speaker's two terminals go to the board's output, never to GND. The
firmware is ready: it plays at power-on, when an aircraft passes within 5 km
and when an aircraft declares an emergency (codes 7500, 7600, 7700). The volume
is set from the menu (*Sound*) and from the app; to try it:
`tools/dev/radarctl.py sound`.

## Battery

| Function | ESP32-S3 | Notes |
|---|---|---|
| Battery measurement | GPIO 1 | a divider of two equal resistors (e.g. 100 kΩ + 100 kΩ) between the battery's positive and GND, the middle point to GPIO 1; turned on in menuconfig |

Which battery, how long it lasts and how to wire it:
[docs/power.md](../docs/power.md).

Do not use GPIOs 35–37 (they belong to the PSRAM), 19–20 (USB), 0, 3, 45 and
46 (boot).

## First power-on

```sh
cd firmware
idf.py -p /dev/ttyACM0 flash          # firmware
idf.py -p /dev/ttyACM0 basemap-flash  # the map (once, after tools/basemap/build_basemap.py)
```

Then, from the computer, with the board on USB:

```sh
tools/dev/radarctl.py wifi add "network name" "password"   # or from the Android app
tools/dev/radarctl.py lcd test                              # test picture
```

### If the display stays dark

The display has two independent circuits: the **controller**, which receives
the picture, and the **backlight**, which makes it visible and is powered only
by the LED pin. The firmware can question the first:

```sh
tools/dev/radarctl.py lcd probe
```

| Answer | Meaning | What to check |
|---|---|---|
| `answers (id 7C 89 F0, status 08 -> 98)` | the controller is powered, connected and obeys | if the screen is dark only the light is missing: the transistor and its wires (see above) |
| `answers but does not obey` | it hears the data line but not the commands | CS, A0, RESET |
| `does NOT answer` | the controller is not reached | VCC, GND, CS, SCK, SDA |
| `A0 line     does NOT work` | the commands' parameters do not get through | the A0 wire |
| `over SPI    the setup does NOT get through` | at full speed the data get spoiled | shorter wires, or a lower SPI clock |

If everything looks fine but the picture is wrong, `lcd peek` reads back a few
pixels of the test picture from the panel's memory and puts them next to the
ones sent. If they match (red `F8 00 00`, green `00 FC 00`, blue `00 00 F8`;
the answer comes shifted by one bit) the data are right and the fault is
electrical: a **washed-out, almost white** picture is the sign of too little
power on the VCC pin (move VCC from 5V to 3V3).

For the backlight: light the screen from the side with a torch; if the picture
can be glimpsed, the panel works and only the voltage on the LED pin is
missing. Look at the transistor's legs and wires, and at the LED pin itself: it
is at the end of the header, the one that most easily ends up outside a row of
the breadboard or makes poor contact when the display's header is not
soldered. A light that works backwards (dark at full brightness, on when the
display rests) means a firmware built without *Backlight on when the pin is
low*. Never connect the LED pin to 5V.

`lcd probe` also repeats the setup: use it after moving a wire, without
restarting. The same result shows on the `panel` line of `status`.

### Tuning the panel

ST7735 displays that look "the same" differ in small details. From the top, the
test picture shows four bands, **red, green, blue and white**, then a gradient
from black (left) to white; all around, a one-pixel white frame and, in the top
left corner, a small black arrow.

| What you see | Command |
|---|---|
| The first band is blue instead of red | `lcd bgr` (to go back: `lcd rgb`) |
| The colors are inverted | `lcd invert` |
| The picture is upside down | `lcd flip` |
| The frame is missing on one side, or there is a row of random pixels | `lcd offset 2 1` (try also `1 2`, `2 3`) |

When everything is right: `lcd save` (it is remembered) and `lcd test` again
to go back to the radar. The commands are given with `tools/dev/radarctl.py`,
for example `tools/dev/radarctl.py lcd offset 2 1`.
