# Wiring

**English** · [Italiano](wiring.it.md)

Board: ESP32-S3 with 16 MB of flash and 8 MB of PSRAM (N16R8 module).
Display: 1.8" 128×160 SPI TFT "v1.1" (ST7735S controller), with the SD slot on
the back.

The numbers are the ESP32-S3's GPIOs. All of them can be changed without
touching the code: `idf.py menuconfig` → *Pocket Radar: board*.

## The whole circuit

![The ESP32-S3 board with the display, the backlight transistor, the card reader, the keys and the amplifier](img/board.svg)

Everything that is wired to the board; the sections below go through it one
part at a time. The coloured wire is 3V3. The card reader is drawn as the
microSD adapter described under [SD card](#sd-card): the slot on the display
takes the same four signals. The five wires on the right go on in the drawing
under [Power](#power-battery-charger-and-switch).

![The board's two rows of pins, seen from above with the antenna at the top, and what goes on each](img/pins.svg)

The board from above, antenna up: filled squares are the pins in use, dashed
ones are the amplifier's. The order is that of Espressif's ESP32-S3-DevKitC-1,
which this board follows; the names printed beside the pins are what counts.
Do not use GPIOs 35–37 (they belong to the PSRAM), 19–20 (USB), 0, 3, 45 and
46 (boot).

The pictures are drawn by `tools/dev/schematic.py`: the circuit is changed
there, and both languages follow.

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

**VCC goes to 3V3, and the jumper J1 on the back of the module is bridged with
a drop of solder.** The module has its own 3.3 V regulator, for those who feed
it 5 V, and J1 goes around it
([the module's drawing](https://www.lcdwiki.com/res/MSP1803/MSP1803-1.8-SPI.pdf)
shows both, with the panel and the card slot on the regulator's output). Fed
3.3 V with J1 open, the regulator cannot hold its output: the panel and the
card get a little less than 3.3 V, and less still while the card draws current
to write. With J1 bridged they get the board's 3V3 as it is. **After that VCC
must never see 5 V**: it would reach the panel and the card directly.

5 V on VCC with J1 open is no way around it: on many ESP32-S3 boards the 5V pin
does not bring out the USB voltage (it needs a solder bridge, often marked
IN-OUT), the controller stays half powered through the signal wires, answers
commands, and the picture comes out **washed out, almost white**. If only one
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

The middle key also wakes the device when it is switched off. With the
battery's switch (under [Power](#power-battery-charger-and-switch)) the same
key switches the power on: one of its legs then goes to the point called K
instead of GPIO 5, which reads it through a diode.

To check the wires: `tools/dev/radarctl.py buttons 20` gives the state of
each line and counts the contacts it sees while you press. The left key used
to be on GPIO 4, next to the others: on the board in use that pin of the header
does not reach the chip (like one of the two 3V3 pins), so it moved to 15.

## SD card

The slot is on the back of the display and has its own four pins, on the short
side opposite the display's (they have to be soldered). Each goes to a pin of
the board:

| Display pin | ESP32-S3 | Notes |
|---|---|---|
| SD_SCK | GPIO 40 | |
| SD_MOSI | GPIO 41 | |
| SD_MISO | GPIO 13 | |
| SD_CS | GPIO 14 | |

**The card's clock and data wires are its own, not the display's.** SD_SCK and
SD_MOSI could go to the display's SCK and SDA (GPIO 12 and 11): the chip tells
the two apart by their CS wires, and with some cards that works (a 4 GB card
took a 105 MB download that way). An 8 GB microSD in an adapter did not:
whenever the display was drawn while the card was being written, sooner or
later, after 0.1 to 23 MB, the card lost its way and answered nothing more
until its power was cut, by taking it out. With the display kept silent the
same card wrote 128 MB without an error; on its own wires, 100 MB with the
display drawing as usual, and then the project's files (135 MB) over Wi-Fi. To
share the wires all the same, put -1 in *SD SCK* and *SD MOSI* (menuconfig,
*Pocket Radar: board*).

The card is fed through the module: J1, under [Display](#display), matters to
it too.

The card must be formatted **FAT32** (those up to 32 GB already are; exFAT is
not read). The device works just as well without it: the card holds the
extras, all in the `pocket-radar/` folder (see
[docs/sd-card.md](../docs/sd-card.md)).

To check: `tools/dev/radarctl.py sd` tells whether the card answers, how big it
is and where the map in use comes from. If it says `none (… FF …)` nobody talks
on the SD_MISO wire: check the four wires. `01` means the card is there and
answered. `tools/dev/radarctl.py sd test` then writes 4 MB to the card, reads
them back and compares, with no network involved: a card can answer, show its
files and still fail there, and then it is the two things above to look at
(its own wires, J1).

### A microSD adapter in place of the slot

The slot adds about 3 mm behind the display. For a thin case it can be
unsoldered, and the adapter sold with a microSD card becomes the card reader:
six thin wires soldered to its gold contacts and to the same GPIOs, with
nothing to change in the firmware.

| Adapter contact | ESP32-S3 |
|---|---|
| 1 (CS) | GPIO 14 |
| 2 (MOSI) | GPIO 41 |
| 3 (GND; 6 is ground too) | GND |
| 4 (VDD) | 3V3 |
| 5 (SCK) | GPIO 40 |
| 7 (MISO) | GPIO 13 |

Contact 9 is the one next to the cut corner, set back from the others; 1 to 8
follow it (the last picture under
[Power](#power-battery-charger-and-switch) shows them). Tin the wires and
touch each contact only briefly: the plastic around it softens. Planned for
the case, not tried yet.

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

## Power: battery, charger and switch

**Built, and tried only in part.** The circuit is on the device, and from the
battery the ● key switches it on and it stays on. Switching off, what happens
with USB plugged in and the battery reading are still to try: the list is at
the end of the section. Which battery, and how long it lasts:
[docs/power.md](../docs/power.md).

![Power: battery, charger, the switch on the middle key, the 3.3 V regulator and the battery reading](img/power.svg)

A lithium cell with its protection goes to a TP4056 charger. The charger's
`OUT+` carries the battery's voltage (3.0 to 4.2 V, red in the drawing) and its
`OUT−` is the ground of everything. An AP2112K-3.3 regulator makes the 3.3 V
for the board's 3V3 pin, from which the display, its light, the card and the
amplifier are fed as before. There is no slide switch: the ● key switches the
regulator on through a transistor, and the firmware keeps it on.

The battery's voltage goes to three places only: Q1's emitter, R4 and the
regulator's VIN. It must never reach the 3V3 pin, a GPIO or the amplifier.

### How it switches on and off

1. **Off.** R1 keeps Q1 closed and R3 keeps EN at 0 V: the regulator is off.
   What still draws from the battery is R4 and R5 (2 µA) and the charger
   module itself.
2. **● pressed.** The point K goes to GND, Q1 opens and EN rises to the
   battery's voltage: the regulator starts, and with it the ESP32.
3. **Staying on.** The firmware puts GPIO 2 high, and through D3 that holds EN
   up when the key is let go.
4. **● held for three seconds.** The firmware lets GPIO 2 go; when the key is
   released EN falls and the power is cut. Switched off from the menu, or by
   *Auto off*, the power goes at once: no key is holding EN up.

D2 lets GPIO 5 read the same key without the battery's voltage reaching the
pin. D1 keeps the board's 3.3 V out of Q1 when there is no battery.

### The parts

| Part | Value | Between |
|---|---|---|
| Q1 | BC327, or any small PNP | emitter on the battery's voltage, collector on EN, base on R1 and R2 |
| R1 | 100 kΩ | Q1's emitter and base |
| R2 | 100 kΩ | Q1's base and D1 |
| R3 | 100 kΩ | EN and GND |
| D1 | 1N4148 | R2 and K, band towards K |
| D2 | 1N4148 | GPIO 5 and K, band towards K |
| D3 | 1N4148 | GPIO 2 and EN, band towards EN |
| R4, R5 | 1 MΩ each | the battery's voltage, GPIO 1, GND |
| C1 | 100 nF | GPIO 1 and GND |
| C2 | 1 µF or more | the regulator's VIN and GND |
| C3 | 1 µF | the regulator's VOUT and GND |

The diodes are small signal ones: a Schottky diode in D2's place lets through,
backwards, enough current to switch Q1 on by itself. R4 and R5 are large
because they stay on the battery with the device off: 2 µA. R1 goes straight
across Q1's two legs, as the 10 kΩ does on the backlight's transistor.

![Which leg is which: the two transistors, the diodes, the regulator chip, an electrolytic capacitor and the card adapter](img/legs.svg)

### The charger

A TP4056 module **with protection** has six pads: the battery on `B+` and
`B−`, the rest of the circuit on `OUT+` and `OUT−`. The kind without
protection has no `OUT` pads: it is not the one for this circuit.

- **Charging current.** These modules usually come set for 1 A, with a
  resistor marked 122 (1.2 kΩ) beside the chip. The current is about 1200
  divided by the resistor in kΩ: 2.4 kΩ in its place gives about 500 mA, which
  suits a cell of 1000 to 1200 mAh and keeps the module cool inside a case.
- **First connection.** With the battery just soldered `OUT+` may read 0 V:
  plugging the charger into USB once wakes the protection.
- **Battery wires.** Cut and strip them one at a time, and check with a
  multimeter which is the positive before soldering.

### The regulator

From the AP2112's datasheet: it starts with EN above 1.5 V and stops below
0.4 V, takes up to 6 V in, gives 600 mA, and is stable with 1 µF capacitors,
ceramic, tantalum or electrolytic (with an electrolytic, the stripe goes to
GND). C2 and C3 sit within a centimetre of the chip.

The chip is a SOT25, 3 mm long with legs 0.95 mm apart: it goes on a SOT-23
adapter board, or upside down with a thin wire on each leg and a drop of glue
over them. Turned over, VIN and VOUT are still at the same end, one facing the
other, and GND is still the middle leg of the three.

Another regulator will do if it has low dropout, gives at least 600 mA and has
an enable pin that is not tied to its input. The common AMS1117 will not: it
needs 4.4 V in and has no enable pin.

### Checks before the board is connected

Three AA cells stand in for the battery and the charger.

1. **The regulator alone.** The cells on VIN and GND, EN joined to VIN: VOUT
   reads 3.3 V. EN on GND: 0 V.
2. **The switch alone.** The cells on Q1's emitter and GND: EN reads 0 V. With
   K touched to GND it reads the cells' voltage; with the wire for GPIO 2
   touched to the cells' positive, about 0.6 V less.
3. **Together.** VOUT reads 3.3 V only while K touches GND.
4. **The battery reading.** The wire for GPIO 1 reads about half the cells'
   voltage, a little less because the multimeter loads it.
5. **The ● key.** With the board on USB and the key moved to K,
   `tools/dev/radarctl.py buttons 20` counts every press.
6. **Last**, VOUT to the board's 3V3 pin, after it has read 3.3 V.

### With USB plugged in as well

The board's own regulator feeds the same 3V3 from USB. Switched off, the
AP2112 connects its output to ground through 60 Ω (it is in its datasheet):
with the board running from USB and the AP2112 off, about 55 mA go to waste
there and the chip warms up. So the firmware keeps EN high whenever it runs,
on USB too; the two regulators then feed 3V3 side by side, and the one set a
little higher does the work.

Two things follow:

- **Plugging USB into the board switches the device on.** The chip starts
  and raises GPIO 2, as after a press of ●.
- **Switched off on USB, the device sleeps.** The power cannot be cut while
  USB feeds the board: the display goes dark and the chip sleeps, with GPIO 2
  still high, until ● is pressed. Every ten minutes it wakes and lets GPIO 2
  go for a third of a second: if USB has been unplugged since, that cuts the
  power. A device switched off on USB and then unplugged can therefore go on
  drawing from the battery, asleep, for up to ten minutes.

The board's RST button, on the battery alone, switches the device off: the
reset lets GPIO 2 go, and the regulator stops before the chip has started
again.

### The firmware's side

- **GPIO 2** is raised by the bootloader, as the first thing it does, so that
  ● need not be kept down while the chip starts. It then stays high through
  restarts, crashes and sleep, until the firmware lets it go to switch off.
  In menuconfig it is *Pin that keeps the power on*, under *Pocket Radar:
  power switch*; -1 there is for a device without this circuit.
- **The bootloader is written by `idf.py flash`**, not by a firmware
  installed from the card or the app. A device that got this firmware that
  way keeps its old bootloader until it is loaded over USB once: until then
  ● has to be kept down until the display lights up.
- **The battery reading** is on GPIO 1 (*ADC input of the battery*), with the
  ratio at 200 for two equal resistors. Until the divider is on the pin the
  reading wanders (between 1.9 and 4.1 V in a few seconds, on the bench) and
  the battery shown means nothing.

### First time on the battery

Only the first of these has been tried on the device so far. With the
firmware loaded over USB, and then USB unplugged:

1. **● pressed and let go.** The device starts and stays on.
2. **● held for three seconds.** The display goes dark; with the key let go,
   the 3V3 pin reads 0 V.
3. ***Auto off* at 5 minutes**, and the keys left alone: the same, by itself.
4. **With USB in the board.** Holding ● darkens the display and 3V3 stays at
   3.3 V; ● switches on again. Unplugged while it is dark, 3V3 falls to 0 V
   within ten minutes.
5. **The battery reading.** `tools/dev/radarctl.py status` shows the
   battery's voltage: compare it with a multimeter on `OUT+`. *Divider ratio*
   in menuconfig corrects a steady difference.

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
