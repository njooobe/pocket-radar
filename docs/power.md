# Power and battery

**English** · [Italiano](power.it.md)

**These are estimates, not current measurements.** The firmware measures for
how much of the time the chip sleeps, at what speed it works and how long the
radios stay awake; the milliamps come from multiplying those shares by the
typical values in the ESP32-S3 datasheet. The backlight and the rest of the
board are not measured: they are assumptions. A USB meter, or a multimeter in
series on the 3V3 wire, turns the estimate into a measurement.

The time asleep is the sum of the sleeps, timed one by one. ESP-IDF's own
statistics book part of it as work at full speed: a core woken just as the
other one goes to sleep counts the whole sleep as its own. With the menu open
and Bluetooth calling out they said asleep 72% where the sleeps add up to 77%
(75% without the way in and out of each), and the estimate drops from 22.0 to
19.6 mA. `power` shows both figures.

## The chip

Shares of time measured on the board with runs of 90 seconds
(`tools/dev/radarctl.py power test 90`, then `power`), aircraft updated every
8 seconds:

| Situation | Asleep | Estimate |
|---|---|---|
| As it was before power saving (never resting) | 0% | 49 mA |
| Wi-Fi, Bluetooth resting, display on | 90% | **7.7 mA** |
| Wi-Fi, Bluetooth resting, display resting | 95% | **5.2 mA** |
| Wi-Fi, Bluetooth calling the phone, display on | 80% | 16.6 mA |
| Wi-Fi and a phone connected and waiting, display on | 77% | 18.1 mA |
| Wi-Fi and a phone connected and waiting, display resting | 82% | 15.2 mA |
| Away from home: the phone brings the aircraft, Wi-Fi looks for known networks | 76–84% | 20 mA in the first minutes, **12** after |
| Switched off, from the menu or by itself | — | microamps |

### Why Bluetooth weighs so much

With Bluetooth on, calling out for the phone or linked to it, the chip wakes
about 30 times a second instead of 10:

- **Wi-Fi wakes at every beacon** of the router instead of one in three: the
  radio is shared between the two in turns that start at each beacon. This is
  how Espressif's radio sharing works, and no setting changes it.
- **Bluetooth wakes the chip** for every call to the phone (once a second)
  and for every turn of a link. An alarm wakes the chip in time for each of
  these, early by as much as the slow clock that times the sleep may be wrong.
  With the chip's 136 kHz oscillator that was 7% of the sleep: 90 ms awake for
  each call, 23 for each turn of a link, which is why stretching the interval
  between turns (from 270 ms to 1 s) changed almost nothing. With the steadier
  internal 17.5 MHz oscillator divided by 256 the alarm comes 2 ms early: 8 ms
  for each call, 6 for each turn.

As it starts, Bluetooth is **always on**: the app finds the device whenever
it is opened, and nobody has to wonder why it does not. It costs about 10 mA,
between a fifth and a third of the battery's hours (the tables below). Whoever
wants those hours sets *Phone* to **When needed** in the menu (or switches off
*Bluetooth always on* in the app), and then Bluetooth is on only:

- when Wi-Fi brings no aircraft (away from home: the phone brings them);
- when the map follows the phone and its position is not known for where the
  device is: just after switching on, or after Wi-Fi has connected again
  (while it stays on the same Wi-Fi network the device has not moved, and the
  position it received is still good);
- while a pairing code is on the display;
- while the device's menu is open: that is how the app gets in;
- for three minutes after the last of these, or after the phone's last
  message;
- for five minutes after switching on.

The phone already paired waits in the background and connects again by itself
when the device calls again; in the background this can take a minute (with
the real phone, far away, it took 45 seconds). For this reason the app, when it
is opened or *Connect now* is tapped, makes a direct attempt: on the real phone
(Android 17, next to the device) the link was up a second and a half after
opening the app.

Before switching Bluetooth off the device tells the app, which shows "The
device is on its own" instead of looking for it.

### Away from home

Without Wi-Fi the sums are different, because the Wi-Fi radio is connected to
nothing: the phone brings the aircraft with an appointment every 100 ms (at
50 ms the chip drew 2 mA more without the data arriving any sooner), and Wi-Fi
switches on only to look for known networks: often in the first minutes, then
once every three minutes, for two and a half seconds. These tests were done
with the computer in place of the phone, one meter away: with a phone far away
the repeats cost a little more.

### The other things that count

- **How often aircraft are asked for** (*Data every* in the menu): each
  request keeps Wi-Fi awake for about a fifth of a second (the answer comes
  compressed, a quarter of its size).
- **The network**: between requests Wi-Fi still wakes for the router's
  beacons and for what the other devices on the network send to everyone.
  On the night of 7 December "Wi-Fi, Bluetooth resting, display on" measured
  10.4 mA instead of 7.7: Wi-Fi stayed awake 6% of the time even without
  requests (8.5% with one every 8 seconds, 6.8% every 30, still a fifth of a
  second each). A quieter network is worth a few milliamps.
- **How many beacons Wi-Fi sleeps through**: one in three today. Listening
  to one in ten (`try listen 10`, not kept after a restart) brought Wi-Fi
  from 4.3–4.9% awake to 3.3%, about 1 mA less, in three runs of 90 seconds
  on the night of 7 December, with no aircraft around; only while Bluetooth
  rests, since with Bluetooth on Wi-Fi wakes at every beacon anyway. Not the
  default yet: a router may drop a device that listens too seldom, and that
  takes hours to show.
- **The zoom**: in narrow views the aircraft move more on the screen and the
  display is redrawn up to five times a second; in wide views, or with an
  empty sky, once a second.
- **The display resting** (*Sleep* in the menu: after 1, 2, 5, 10 or 20
  minutes without keys, or never, which is how it starts): with the display
  off, no aircraft are asked for.
- **The dimmed light** (*Dim* in the menu: after 30 seconds, as it starts, 1,
  2 or 5 minutes, or never): after a while without touching the keys the
  backlight drops to half brightness, which to the eye is half but for the
  battery is a quarter of the current. Any key brings it back up (and still
  does its job); so does a pairing code or an aircraft in an emergency.
- **Switching itself off** (*Auto off* in the menu: after 5, 10, 15, 20 or 30
  minutes without keys, or never, which is how it starts): a device left on
  in a bag switches off as with the key held for three seconds, and ● switches
  it on again. It waits for a firmware being installed, a file coming to the
  card and a pairing code on the display. The time counts from the last key:
  what the app does is not a key.
- **One after another**: the light is lowered, then the display rests, then
  the device switches off. The later one is as chosen; an earlier one can be
  set only to the times that come first (the app shows the others greyed
  out), and choosing a later one sooner shortens the earlier ones: with *Auto
  off* at 5 minutes, a *Sleep* of 10 becomes 2 and a *Dim* of 5 becomes 1.

## The rest (assumptions)

| Part | Current |
|---|---|
| Display backlight at 100% | 20–40 mA (30 in the sums) |
| Display controller, SD card idle | 1–2 mA |
| The board's regulator and LED | 3–10 mA (6 in the sums) |
| Speaker amplifier | almost nothing when off; 2 mA without the SD wire |

The light is switched by a transistor on GPIO 7 (see
[hardware/wiring.md](../hardware/wiring.md)): resting and switching off take it
away, 70% brightness halves what it draws and the dimmed light brings it to a
quarter. The current follows the square of the chosen brightness, because the
eye is not linear: at 50% the light draws a quarter, at 70% half.

## How long it lasts

About 85% of a lithium cell's capacity is usable (below 3.4 V the regulator no
longer holds 3.3 V).

| Use | Estimated total | 1100 mAh | 2000 mAh | 3000 mAh |
|---|---|---|---|---|
| At home on Wi-Fi, display always on at 100% | 56 mA | 17 hours | 30 hours | 45 hours |
| The same at 70% | 41 mA | 23 hours | 42 hours | 62 hours |
| At home, light dimmed most of the time | 34 mA | 27 hours | **50 hours** | 75 hours |
| Away from home with the phone, display on at 100% | 50 mA | 19 hours | 34 hours | 51 hours |
| Away from home, light dimmed most of the time | 28 mA | 33 hours | 61 hours | 91 hours |
| Display resting, Wi-Fi | 23 mA | 40 hours | 73 hours | 110 hours |

That is with Bluetooth always on, as the device starts, and the phone
connected and waiting. With *Phone* on **When needed** the rows at home become
these (away from home Bluetooth is on either way):

| Use | Estimated total | 1100 mAh | 2000 mAh | 3000 mAh |
|---|---|---|---|---|
| At home on Wi-Fi, display always on at 100% | 46 mA | 20 hours | 37 hours | 56 hours |
| The same at 70% | 30 mA | 31 hours | 56 hours | 84 hours |
| At home, light dimmed most of the time | 24 mA | 39 hours | **72 hours** | 108 hours |
| Display resting, Wi-Fi | 13 mA | 71 hours | 129 hours | 193 hours |

"Light dimmed most of the time" is the device set down and watched without
touching it: the light comes back to full for half a minute at every key. The
uncertainty is 30% either way, almost all of it in the backlight and the
board.

## What to buy

- **A 1S 3.7 V LiPo cell with a protection circuit**, size **103450**
  (10 × 34 × 50 mm, 1800–2000 mAh): it fits behind the display. The 603450
  (6 mm, 1000–1200 mAh) if it must be thinner; an 18650 of 3000 mAh if
  thickness does not matter.
- **A TP4056 USB-C charger with protection** (the version with DW01 and two
  chips, `OUT+`/`OUT-` outputs).
- **A low-dropout 3.3 V regulator, at least 600 mA**: Wi-Fi has peaks of
  340 mA. A small board with an AP2112K-3.3, ME6211 or RT9080 is fine; an
  AMS1117 is not (it needs 4.4 V in). Its output goes to the 3V3 pin, which
  works; this board's 5V pin is not reliable. For the switch on the ● key it
  needs an enable pin that is not tied to its input: the AP2112K has one.
- No "power bank" boards (IP5306 and the like): below 50 mA they switch
  themselves off, and this device draws less.
- No slide switch: the ● key switches the regulator on and off, with a small
  PNP transistor, three diodes and three resistors.
- Two 1 MΩ resistors and a 100 nF capacitor to measure the charge on GPIO 1.

The circuit, drawn and explained part by part, is in
[hardware/wiring.md](../hardware/wiring.md), with what happens when USB is
plugged in as well. It is built and switches the device on; switching off and
the battery reading are still to try.

## Running the tests again

```sh
tools/dev/radarctl.py try away on     # as away from home: Wi-Fi looks for networks and finds none (off to go back)
tools/dev/radarctl.py try listen 10   # Wi-Fi listens to one beacon in ten instead of three, until a restart
tools/dev/radarctl.py power test 90   # USB stays quiet for 90 seconds: the chip sleeps as on a battery
tools/dev/radarctl.py power           # shares of time, wake-ups a second, estimate, who worked
tools/dev/radarctl.py power tasks 10  # who keeps the processor awake (with USB connected)
tools/dev/radarctl.py power stacks    # how much of its stack each task has never needed
```

With a computer on the USB port the chip does not sleep (the port would stop
answering): this is why `power test` exists.
