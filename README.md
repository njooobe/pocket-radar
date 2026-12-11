# Pocket Radar

**English** · [Italiano](README.it.md)

A pocket viewer that shows the aircraft flying around you on a map, live.
ESP32-S3, 128×160 TFT display, three keys. It works on its own over Wi-Fi, or
through an Android phone over Bluetooth.

![The device's screens](docs/img/screens.png)

The picture above comes from the simulator on the computer, which runs the
same code as the device.

## What it does

- A map of the world on board (coasts, borders, rivers, lakes, urban areas,
  cities and airports), eight zoom levels from 600 to 5 km across.
- 61 000 runways, from 150 km across down, with
  a dotted line five nautical miles out of each end of the long ones: where
  aircraft line up to land (*Runways*, under *Map* in the menu).
  In the two closest views a runway is as wide as it really is, and with the
  map for the SD card the airports show their aprons, taxiways and terminals.
- Mountains and valleys shaded on the map, as if lit from the north-west, when
  the SD card has the relief of the world: 105 MB the device downloads by
  itself (*Relief*, under *Map* in the menu; [docs/sd-card.md](docs/sd-card.md)).
- Aircraft updated every few seconds and moved smoothly in between; a card for
  each flight with route, altitude, speed, track, climb or descent, distance,
  model and registration.
- A page about the route, after the one about the flight: how far along the
  aircraft is, how far it has to go, and an estimate of the time left and of
  the landing. It is there when the route's two airports are known.
- A page about the aircraft itself, the last one: the name
  of its type, the airline, how many engines of which kind, the weight class.
  It needs the names of aircraft and airlines on the SD card, a quarter of a
  megabyte the device downloads by itself ([docs/sd-card.md](docs/sd-card.md)).
- Where an aircraft has been and where it is going: the selected one trails
  the path it has flown since the device first saw it, and a dashed line runs
  ahead of it to where it will be in the next minutes if it keeps going, with
  a mark at each minute. The others can have a short tail too, or dots behind
  and a line ahead as on a radar screen (*Trails*, under *Map* in the menu).
- Two ways to get the data, chosen by itself: **Wi-Fi** when a known network is
  around, otherwise the **phone** over Bluetooth.
- An Android app to choose the places to watch, give the device Wi-Fi networks
  and set up its screen. With "Follow the phone" the map moves with you.
- With an **SD card**, a much more detailed map (roads, railways, 227 000
  towns), the log of warnings and firmware updates without a cable. The card
  is managed from the menu and from the app. The map is among the
  [releases](https://github.com/njooobe/pocket-radar/releases): with Wi-Fi the
  device downloads it by itself, otherwise the app downloads it and sends it
  over Bluetooth, also to a new or formatted card:
  [docs/sd-card.md](docs/sd-card.md).
- Warns when an aircraft passes within 5 km and when one declares an emergency
  (it draws it in red); with a small speaker it can be heard too.
- Speaks English or Italian, chosen from the menu or the app; the names on the
  map follow (MUNICH, MONACO DI BAVIERA).
- Made for a battery: between one drawing and the next the processor sleeps,
  the radios wake only when needed and the display light dims when nobody
  touches the keys. Bluetooth is always on as it starts, so that the app
  finds the device at once; set to *when needed* it stays off until the phone
  is needed (to connect the app at home, open the device's menu) and the
  battery lasts about a third longer. The numbers and the choice of
  battery are in [docs/power.md](docs/power.md).

## Status

| Part | Status |
|---|---|
| Firmware (Wi-Fi, map, aircraft, routes, menu, alerts) | tested on the real board |
| Display, three keys, SD card | wired and tested ([hardware/wiring.md](hardware/wiring.md)) |
| Bluetooth (pairing with a code, data from the phone, settings) | tested with an Android phone and with the "fake phone" on the computer |
| Android app | builds, automatic tests pass (including its screens, drawn on the computer), used with a real phone; the newer sections (sound, battery, SD card) are **still to try** on the phone |
| Power saving | on; the shares of time are measured, the milliamps are an estimate to confirm with a meter |
| Bluetooth on only when needed | tested on the device and with the real phone: Bluetooth goes off by itself two and a half minutes after the phone's last message, the app shows the "on its own" notice, and on opening the app the link is up in a second and a half. *Connect now* is **still to try** on the phone |
| Display light that dims by itself | tested on the board, with the transistor on GPIO 7 ([hardware/wiring.md](hardware/wiring.md)) |
| Firmware update from the SD card | tested on the board, including the automatic return to the previous firmware when the new one does not start |
| SD card from the phone and the menu | tested on the device with the "fake phone": card formatted from the phone and the 22 MB map sent back over Bluetooth (47 KB/s), lost pieces and resuming after a dropped link, firmware sent and installed; menu tested on the display, also downloading the detailed map over Wi-Fi (21 MB in 80 s) and cutting Wi-Fi halfway, which leaves the map that was there. With the list of files: the device read it, found the map missing, downloaded it (22 MB in 85 s) and said so to the fake phone, also when the fake phone asked for it; the names of aircraft and airlines came the same way (offered as 260 KB, downloaded in a few seconds) and the aircraft's page showed the aircraft flying at that moment. The app's section, and the map downloaded by the phone, are **still to try** on a phone |
| English and Italian | device, app and map names. On the board: the menu switches language and the choice survives a restart; the map names are checked in the simulator and by the tests. The Italian app is **still to try** on the phone |
| Speaker | firmware ready, **still to try** when the amplifier arrives |
| Battery | [docs/power.md](docs/power.md) says which battery, and [hardware/wiring.md](hardware/wiring.md) has its circuit, now built: from the battery, ● switches the device on and it stays on. Switching off, USB plugged in as well and the battery reading are **still to try** |
| Case | a layout is drawn to scale, as a proposal to agree on: [hardware/case.md](hardware/case.md). Several parts are **still to measure**; nothing is modelled or printed |

## Using the device

| Where | ◀ / ▶ | ● short | ● held |
|---|---|---|---|
| Map | zoom | selects the aircraft nearest the center | menu |
| Map with an aircraft selected | previous / next aircraft | flight card | clears the selection |
| Flight card and its pages | turn the pages about that aircraft: its flight, its route (when both airports are known), the aircraft (when the SD card has the names of aircraft) | back to the map, the aircraft still selected | back to the map without a selection |
| Menu | previous / next item | changes the item | leaves |
| SD card (from the menu) | previous / next action | does it (*Format* asks for a second OK) | back to the menu |
| Moving the map (◀ and ▶ together) | turn the arrow | moves the map where the arrow points | back to the map |
| What the map shows (*Map* in the menu) | previous / next thing | changes it | back to the map |

Holding ● for three seconds switches the device off; pressing ● switches it on
again. The menu changes the place, the brightness, after how long the light dims (*Dim*), the
display rests (*Sleep*) and the device switches itself off (*Auto off*), the
units, how often to ask for aircraft, the volume, when to keep Bluetooth on (*Phone*: always, or when needed) and the language;
*Info* shows the link, whether the phone is connected, the map in use and the
SD card; *SD card* shows the space and lets you eject the card, mount it (also
one put in while the device is on), format it and, with Wi-Fi, download the
detailed map onto it. When the card holds a new firmware, *Update* appears too.

*Map* in the menu chooses what the map shows, with the map itself in sight: a
strip under it has one thing at a time, ◀ ▶ go from one to the next, ● changes
it and the map above shows the change at once; ● held goes back to the map.
The things are the filter (all, airborne only, above FL200, below FL100),
whose path the map draws (*Trails*: the selected aircraft's, a tail for all,
or radar style), the runways (*Runways*: off, on, or with the dotted
lines of the approach) and, when the SD card has the relief, the shape of the
land (*Relief*: off, shaded, or tinted, which also makes the high ground
lighter).

◀ and ▶ pressed together on the map, or *Move map* in the menu, move the view
with the keys: an arrow from the middle shows where ● takes it,
a quarter of the screen a press, and ◀ ▶ turn the arrow an eighth of a turn.
The two keys together again, or ● held, go back to the map and its zoom. A
cross marks the middle of a moved map: it stays there, with the aircraft
around it, until a place is chosen again (from the app, or from the menu: its
first row, so ● held and then ● brings the map back). *Save place* then
keeps it among the places (at most six), named after the nearest city or town
the map shows, or by its coordinates when there is none, with a number when
another place has that name already ("ROME 2"); the app can rename it.

![Moving the map: a cross in the middle with an arrow to the east, Rome below to the left, and at the bottom what the keys do](docs/img/lcd-move.png)

The dot at the top left says where the data come from: green Wi-Fi, blue the
phone, orange no link.

## Getting it running

Once only. The commands run from the repo's folder.

**1. The map** (downloads the public data and makes `out/basemap.prmap`, 7 MB):

```sh
uv run tools/basemap/build_basemap.py
```

**2. The firmware** ([ESP-IDF](https://docs.espressif.com/projects/esp-idf/) 5.5):

```sh
cd firmware
idf.py build
idf.py -p /dev/ttyACM0 flash
idf.py -p /dev/ttyACM0 basemap-flash     # the map: only the first time, or when it changes
```

**3. The wiring** of display and keys: [hardware/wiring.md](hardware/wiring.md),
which also explains how to correct the panel's colors and margins.

**4. The Android app** (Android 12 or later):

```sh
cd android
./gradlew assembleRelease
adb install app/build/outputs/apk/release/app-release.apk
```

It needs JDK 17 or later (Android Studio's is fine:
`export JAVA_HOME=/opt/android-studio/jbr`). The APK is signed with the
development key of the computer that builds it.

Open the app, tap *Find the device* and type the six-digit code shown on the
display. Then add a Wi-Fi network and the places you care about.

The network can also be given over USB, without a phone:

```sh
tools/dev/radarctl.py wifi add "network name" "password"
```

## How the repo is organized

| Folder | Contents |
|---|---|
| `firmware/` | ESP-IDF firmware. `components/core` is the portable part (graphics, map, aircraft, screens, protocol): it does not depend on the hardware and runs the same on the computer. |
| `android/` | Android app (Kotlin, Jetpack Compose): settings, and a data bridge over Bluetooth. |
| `protocol/` | The Bluetooth protocol, one for firmware and app, with shared test vectors. |
| `tools/` | `basemap` builds the map, `fontgen` the font, `sim` is the simulator, `dev/radarctl.py` talks to the board over USB, `fakephone` plays the phone from the computer. |
| `hardware/` | [Wiring](hardware/wiring.md), with the schematic, and the [case](hardware/case.md)'s layout. |
| `docs/` | [Architecture](docs/architecture.md), [SD card](docs/sd-card.md), [power and battery](docs/power.md), the project page (`docs/index.html`). |

Every document is in English, with its Italian twin next to it (`.it.md`).

## Developing

Before each commit `tools/dev/check.sh` runs every CI check locally: the
documents (each has its Italian twin, and every link leads to a file), the
portable part, the protocol vectors, the fake phone, the firmware and the app
(tests, lint, APK).

Without hardware:

```sh
cmake -S tools/sim -B build -G Ninja && cmake --build build
ctest --test-dir build                          # tests of the portable part and the protocol
./build/pr_sim --map out/basemap.prmap --traffic tools/sim/samples/rome.json --sheet out/screens.png
./build/pr_sim --map out/basemap.prmap --traffic tools/sim/samples/rome.json --scene detail --lang it --out detail.png
cd android && ./gradlew testDebugUnitTest       # the app's tests; they also draw its screens in app/build/screens
tools/dev/doc_images.py                         # every picture in docs/img, in English and in Italian
```

With the board on USB:

```sh
tools/dev/radarctl.py status                    # the device's state
tools/dev/radarctl.py shot screen.png           # a picture of the screen
tools/dev/radarctl.py key r r o                 # presses keys: l, r, o (●), h (● held)
tools/dev/radarctl.py warnings                  # the firmware's latest warnings, with their time
tools/dev/radarctl.py lcd probe                 # does the display answer? (see hardware/wiring.md)
tools/dev/radarctl.py power                     # how much the processor sleeps, how long the radios stay awake
tools/dev/radarctl.py sd put file name          # sends a file to the SD card over Wi-Fi
tools/dev/radarctl.py update                    # which firmware runs, and whether the card has one to install
tools/dev/radarctl.py try away on               # as away from home: looks for Wi-Fi networks and finds none (off to go back)
tools/dev/radarctl.py help                      # every command
tools/fakephone/fakephone.py --serial /dev/ttyACM0   # the computer plays the phone over Bluetooth
```

If the device gets no aircraft over Wi-Fi: the `wifi` line of `status` gives
the signal, the channel and the radio's sleep, the `services` line which
service answers; a `ping` from the computer to the device's address shows
whether the network loses packets. `try wifisleep none` (the radio never
sleeps) and `try wifiwide off` (no double-width channel) tell whether power
saving or the channel width is to blame. Note: the device uses only the
2.4 GHz band; a computer on the same network often uses the 5 GHz one and does
not notice the disturbances.

Whoever changes the protocol updates `protocol/ble-protocol.md` (and its
Italian twin) and regenerates the vectors with
`./build/pr_vectors > protocol/test-vectors.json`: the tests of the firmware,
the app and the fake phone all compare against that file.

Every change goes through CI (`.github/workflows/ci.yml`): documents, portable
part, firmware and app.

## License

Pocket Radar (firmware, app and tools) is free software: you can redistribute
it and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation, either version 2 of the License or
(at your option) any later version. It comes with no warranty. The full text
is in [LICENSE](LICENSE).

"Any later version" is what lets the firmware and the app be shared together
with the libraries they are built on, which are under the Apache 2.0 license
(ESP-IDF, NimBLE, AndroidX): the Free Software Foundation considers that
license incompatible with version 2 alone. The font and the map data keep
their own licenses, below.

## Third-party data and licenses

- Map: [Natural Earth](https://www.naturalearthdata.com/) and [OurAirports](https://ourairports.com/), public domain.
  Runways, taxiways, aprons and terminals: © [OpenStreetMap](https://www.openstreetmap.org/copyright) contributors,
  [Open Database License](https://opendatacommons.org/licenses/odbl/1-0/). The map files made from them (`basemap.prmap`, the built-in
  one and the one for the SD card) are offered under that license; the device says so on its *Info* screen.
  The SD card's detailed map also holds the names of towns from
  [GeoNames](https://www.geonames.org/), licensed [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
- Relief (the SD card's `relief.prrel`): made from
  [ETOPO 2022](https://www.ncei.noaa.gov/products/etopo-global-relief-model), the global relief model of NOAA's
  National Centers for Environmental Information, public domain (doi:10.25921/fd45-gt74).
- Names of aircraft types and airlines (the SD card's `aircraft.prair`): the
  [Mictronics aircraft database](https://github.com/Mictronics/aircraft-database),
  made available under the [Open Database Commons Attribution License 1.0](https://opendatacommons.org/licenses/by/1-0/).
- Font: Silkscreen, SIL Open Font License 1.1 (`tools/fontgen/OFL.txt`); the
  bitmaps made from it (`firmware/components/core/src/font_data.cpp`) keep that license.
- Aircraft positions: [adsb.fi](https://adsb.fi) (personal, non-commercial use
  only, at most one request a second), with [adsb.lol](https://adsb.lol) (ODbL
  data) as the fallback: without a key adsb.lol grants 500 requests a day, that
  is one hour at one request every 8 seconds. A service that answers "too many
  requests" (429) is left alone for as long as it asks
  (`firmware/components/core/include/pr/providers.h`). Routes from
  [adsbdb.com](https://www.adsbdb.com). These are free services run by
  volunteers: the device asks for data only while its screen is on.
