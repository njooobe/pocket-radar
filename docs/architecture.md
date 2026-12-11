# Architecture

**English** · [Italiano](architecture.it.md)

## In one picture

```
             Internet                                Internet
                │                                        │
        ┌───────┴────────┐   Bluetooth LE     ┌──────────┴──────────┐
        │  Pocket Radar  │◄──────────────────►│   Android phone     │
        │   (ESP32-S3)   │  settings,         │  app + background   │
        │                │  aircraft, routes, │  service            │
        └───────┬────────┘  position          └─────────────────────┘
                │ Wi-Fi (when a known network is around)
                ▼
     adsb.fi / adsb.lol (aircraft), adsbdb.com (routes)
```

The device can do everything on its own: it downloads the aircraft, draws the
map it carries and shows the routes. The phone is there for two things:
changing the settings comfortably, and acting as a bridge to the Internet
where there is no Wi-Fi.

## Where the data come from

The rule lives in `firmware/main/sources.cpp`:

1. When Wi-Fi is connected and answering, the device downloads by itself. It
   costs the phone nothing.
2. When Wi-Fi is missing, or fails twice in a row, the device asks the phone
   for the aircraft (a *View* message carrying the "I need aircraft" flag). As
   soon as Wi-Fi works again it tells the phone, which stops.
3. With the screen off, nobody downloads anything.

Bluetooth follows the same logic (`pr/phone_link.h`, with its tests): it stays
off until the phone is needed, because an open link doubles what the chip
draws. It comes back on when Wi-Fi brings no aircraft, when the map follows
the phone and does not yet know where it is, while the menu is open and for
five minutes after switching on; the menu can keep it always on. The numbers
are in [power.md](power.md).

Between one update and the next the aircraft are moved along their track at
their speed, so the movement is smooth even with data every 8 seconds.

## Firmware

```
firmware/
  components/
    core/      the portable part: no dependency on ESP-IDF
    board/     display, keys, backlight, battery, SD card, speaker, power off
    storage/   settings and Wi-Fi networks (NVS), the map (a partition mapped into memory)
    net/       Wi-Fi, HTTPS, the aircraft services, the clock
  bootloader_components/
    power_hold/  the pin that keeps the power on, raised before the firmware starts
  main/        puts the pieces together: interface, data sources, Bluetooth, USB console
```

### The portable part (`components/core`)

C++17 without dependencies: it builds the same for the ESP32 and for the
computer. It holds everything that decides *what you see*:

| File | Job |
|---|---|
| `canvas`, `font`, `sprites`, `theme` | drawing on an RGB565 picture in memory, text, aircraft shapes, colors |
| `geo` | projection, distances, moving along a track |
| `basemap` | reading and drawing the map ([format](../tools/basemap/FORMAT.md)) |
| `relief`, `inflate` | the shape of the land for the map to shade: for a view, the few tiles of the relief it covers, inflated and brought to the pixels ([format](../tools/relief/FORMAT.md)). The inflater is here and not the chip's, so that the computer reads the same file with the same code |
| `traffic` | the table of aircraft, the path each has flown since it was first seen, and the routes already asked for |
| `adsb_json` | reads the services' answer by walking through the text, without building a copy of it in memory |
| `gzip` | the answer comes compressed, a quarter of the text: this finds the compressed bytes and the checksum, and the chip's ROM inflates them |
| `protocol`, `settings` | Bluetooth messages and settings ([protocol](../protocol/ble-protocol.md)) |
| `phone_link` | when Bluetooth must stay on and when it can rest |
| `map_file` | the map read from a file (the SD card) through a small cache |
| `file_receiver` | a file coming from the phone for the card: pieces in order, resuming, writing in blocks and the checksum, without knowing about Bluetooth or cards (the tests use a fake card in memory) |
| `keys` | from the lines of the three keys to what was pressed: taps, holds, repeats, the two side keys together (the tests press them) |
| `ui`, `ui_screens`, `strings`, `format` | screens, what the keys do, texts in each language, units |

The interface talks to the rest through `pr::Host` (in `ui.h`): a few
functions such as "the view changed", "I need this flight's route", "set the
brightness". The firmware and the simulator each give their own version. This
is why every screen can be tried and photographed on the computer
(`tools/sim`), and why the tests (`tests/test_main.cpp`) run in a fraction of a
second.

### On the board

| Task | Where | What it does |
|---|---|---|
| interface | `main.cpp` | reads the keys, updates and draws a picture when needed (from 5 times a second down to once, depending on how much the aircraft move), sends to the display only the rows that changed |
| sources | `sources.cpp` | downloads aircraft and routes over Wi-Fi, decides when to ask the phone |
| Bluetooth | `ble.cpp` | pairing, receiving messages; a separate task sends the answers |
| console | `console.cpp` | service commands on the USB port (`tools/dev/radarctl.py`) |
| SD card | `card.cpp`, `card_files.cpp`, `journal.cpp`, `update.cpp` | the detailed map, the log of warnings, files received over Wi-Fi or from the phone (a task writes them to the card), the files of the project's list (`data/files.txt`, read by `pr/data_list.h`: the detailed map, the aircraft tables, which `pr/aircraft_info.h` reads from memory, and the relief, read a few tiles at a time like the map) downloaded from its releases in a task of its own, a new firmware to install. Mounting, ejecting and formatting belong to the interface task: the card may be on the display's wires, and then the two must not talk at once; right after mounting a card it removes what transfers cut short left half written |
| power | `power.cpp` | lets the chip sleep when no computer listens on USB, measures how much it sleeps |
| sound | `sound.cpp` | the device's few sounds, computed while they play |

The shared state (`app.h`: settings, aircraft, routes, interface) is guarded by
a single mutex. Whoever downloads from the network takes it only to copy the
result in, never while waiting.

### Memory

The 16 MB flash is split like this (`partitions.csv`):

| Partition | Size | Contents |
|---|---|---|
| `nvs` | 24 KB | settings, Wi-Fi networks, Bluetooth pairings |
| `ota_0`, `ota_1` | 3 MB each | the firmware (1.5 MB today); a new firmware from the SD card is written to the one not running, and the bootloader goes back to the old one if the new one does not start |
| `basemap` | 8 MB | the map (7 MB today), read straight from the flash |
| `storage` | 1.9 MB | free |

The 8 MB of PSRAM hold the large buffers (the services' answer, the
pictures); internal memory stays for Wi-Fi, Bluetooth and TLS.

## Android app

```
android/app/src/main/java/app/pocketradar/
  ble/       Protocol.kt (messages), RadarLink.kt (the link), DeviceScanner.kt (search),
             FileSender.kt (a file for the card: window, resuming)
  data/      AdsbApi.kt (aircraft and routes), PosixTimeZone.kt (time zone for the device),
             CardFiles.kt (the firmware the app carries for the card),
             DataFiles.kt (the project's list of files, and the download of the map for a device without Wi-Fi)
  gateway/   GatewayService.kt (background service), Radar.kt (shared state)
  ui/        Compose screens
```

`GatewayService` is a foreground service: it keeps the link, answers the
device's requests (aircraft, routes, position) and shows a notification with a
*Stop* button. The screens never talk to Bluetooth directly: they read
`Radar.state` and ask for changes with `Radar.configure { … }`, which the
service sends.

The app speaks English, and Italian on a phone set to Italian
(`res/values-it`). It uses no outside library beyond AndroidX and collects no
data: the requests go from the phone to the public aircraft services, with
only the position of the map's center.

## Protocol

A Bluetooth service with two characteristics (one each way). Every message is
a type byte followed by the data, split into packets when it does not fit in
one. The settings travel as a list of "tag, length, value", so new ones can be
added without breaking older versions. The link is encrypted and needs the
code shown on the display. The details are in
[protocol/ble-protocol.md](../protocol/ble-protocol.md).

So that the two sides cannot drift apart, `protocol/test-vectors.json` holds
sample messages generated by the firmware's C++ code; the tests of the app and
of the fake phone check that they produce the same bytes.

## How to extend it

| I want… | I touch… |
|---|---|
| a new setting | `settings.h/.cpp` (a new tag), `Protocol.kt`, the app's screen; then I regenerate the vectors |
| a new screen | `ui.h` (`Screen`), `ui.cpp` (keys), `ui_screens.cpp` (drawing), its texts in `strings.h/.cpp`; I try it with `pr_sim` |
| a new language | `Language` in `strings.h` and a table in `strings.cpp` (a test checks that every text fits), `res/values-xx` in the app; the map carries two names, English and Italian (`build_basemap.py`) |
| another aircraft service | `net/adsb_client.cpp` on the device, `AdsbApi.kt` in the app |
| richer maps | `tools/basemap/build_basemap.py`: the format leaves room for more detail ([format](../tools/basemap/FORMAT.md)) |
| another board or display | only `components/board`, and the pin in `bootloader_components/power_hold` |
| the battery | `board/battery.cpp` and `board/power.cpp` are already there: the pins are in menuconfig, the circuit in [hardware/wiring.md](../hardware/wiring.md) |
