# The SD card

**English** · [Italiano](sd-card.it.md)

The slot on the back of the display is optional: without a card the device
works just the same. With a **FAT32** card in it (wiring in
[hardware/wiring.md](../hardware/wiring.md)) it uses what it finds in the
`pocket-radar/` folder:

| File | What it is for |
|---|---|
| `basemap.prmap` | a map in place of the built-in one (same format, it can be larger and more detailed) |
| `aircraft.prair` | the names of aircraft types and airlines: with it a flight's pages include one about the aircraft |
| `relief.prrel` | the shape of the land: with it the map shades mountains and valleys |
| `firmware.bin` | a new firmware to install: the menu shows an *Update* item |
| `log.txt` | the firmware's warnings with date and time: it stays after switching off. Past 256 KB it becomes `log.old` |

The device creates the folder and the log. The card is managed from three
places: the app (which can also put the map and the firmware back on it), the
device's menu, and the computer.

## From the app

With the device connected, the **SD card** section says how big the card is,
how much space is left and which files are on it, and lets you:

- **download the detailed map** onto the card. The map is not inside the app:
  it is among the project's releases, and the section says when the card
  lacks it or has an older one (*New: the detailed map*). One button,
  *Download onto the card*, brings it by the quicker way there is: a device
  with Wi-Fi downloads it by itself in about two minutes; otherwise
  the phone downloads it and sends it over Bluetooth, about eleven minutes
  for its 30 MB. Either way the section and the app's notification say how far along
  it is, and so does the device's SD card screen; meanwhile the device keeps
  showing the aircraft. The names of aircraft and airlines come the same
  way, with the same button: a quarter of a megabyte. So does the relief,
  which is the large one: 105 MB, about seven minutes for a device with
  Wi-Fi and about thirty-five over Bluetooth;
- **copy the firmware** the app carries, in half a minute;
- **install** the firmware waiting on the card (the device restarts, with the
  same settings);
- **delete** a file, **eject** the card before taking it out and **mount** it
  (also one just put in), **format** it (after a confirmation).

The file arrives under another name and takes its real one only when it is
complete and its checksum matches: an interrupted file does not touch the old
one. If the link drops halfway (the phone walks away, the device switches off
for a moment), the next time the file picks up from where it had got to; if
the device restarted in the meantime, it starts over. The rules are in
[protocol/ble-protocol.md](../protocol/ble-protocol.md), "Files for the card".

The app carries the firmware only if it was there when the app was built
(`firmware/build/pocket_radar.bin`), and offers it only when its version
differs from the device's. Which files to download it learns from a short list
the project publishes ([below](#the-list-of-files)); without internet on the
phone the section says it could not check, and nothing else changes.

## From the device's menu

The **SD card** item (a long OK opens the menu) shows the card's state, the
space, the map in use and a file coming from the phone. At the bottom are the
actions, chosen with ◀ ▶ and done with OK:

- **Eject**: the device stops using the card and goes back to the built-in
  map; the card can be taken out. **Mount** takes it back, and also takes a
  card put in while the device is on: the slot does not tell when one goes in.
- **Format**: the first OK asks *Erase all?*, the second (within five seconds)
  erases the card and makes it FAT32 again. It is also the way out for a card
  the device cannot read: those above 32 GB leave the factory in exFAT.
With Wi-Fi the screen has one more row, **Data**. When the screen opens the
device reads the project's list of files and says *Up to date*, or *New* with
how much there is to download (*No answer* when the list did not come). Then:

- **Download data**, there only when something is new: the device downloads
  it onto the card, the 30 MB of the detailed map in about two minutes,
  and starts using it. The row shows how far it got; the device can be used
  meanwhile, and a note tells the end wherever you are (*Data updated* or
  *Download failed*). If a file does not arrive whole, or its checksum does
  not match, the one already on the card stays.

The *Info* item tells whether the card is seen and which map is in use.

## The detailed map

The built-in map (7 MB) stops at coasts, borders, rivers, the main cities,
the airports with scheduled flights and the runways. The one for the card
(30 MB) adds, from the 75 km view down, **main roads, railways, 227 000 towns
and 6 300 minor airfields**, and in the two closest views the airports'
ground: **aprons** from 10 km, **taxiways and terminals** at 5 km.

A ready-made copy is attached to the project's
[releases](https://github.com/njooobe/pocket-radar/releases). The device takes
it from there by itself over its Wi-Fi (*Download data*, above), and the app
brings it when the device has none (*Download onto the card*). By hand:
download `basemap.prmap` from the latest map release and copy it into the
card's `pocket-radar/` folder, with a card reader or with `sd put` (below); or
have the device fetch any address, from the computer:

```sh
tools/dev/radarctl.py sd fetch https://github.com/njooobe/pocket-radar/releases/download/map-2026-12-07b/basemap.prmap basemap.prmap c36f5884
```

The last word is the file's checksum: if what arrives does not match it, the
old map stays. To build the map yourself:

```sh
uv run tools/basemap/build_basemap.py --card     # makes out/basemap-card.prmap
```

### The list of files

Neither the firmware nor the app has the map's address written inside. Both
read [`data/files.txt`](../data/files.txt) from the repository's main branch:
a line for each file, with the name it has on the card, the version of its
format, its size, its CRC-32 and where it is. A new map is a new release and
a new line: no new firmware, no new app. A file can be there in more than one
format, and each firmware takes the one it reads.

The device writes down the size and checksum of every file it receives whole
in `pocket-radar/data.txt`, and that is how it tells the list's file from an
older one. A map copied with a card reader is told by its size alone.

To publish a new map: build it, attach `out/basemap-card.prmap` to a new
release under the name `basemap.prmap`, then write the list and push it:

```sh
tools/dev/data_list.py --tag map-2026-12-07     # writes data/files.txt for that release
tools/dev/data_list.py --check                  # every line well formed
```

The list goes last: devices and phones start asking for the file as soon as
they read it.

The town names come from [GeoNames](https://www.geonames.org/) (CC BY 4.0
license). Runways, taxiways, aprons and terminals are
© [OpenStreetMap](https://www.openstreetmap.org/copyright) contributors: the map is offered under the
[Open Database License](https://opendatacommons.org/licenses/odbl/1-0/), and the device's *Info* screen carries the
credit. The rest comes from Natural Earth and OurAirports. The built-in map
has the same sources, without GeoNames.

## The names of aircraft and airlines

The traffic says each aircraft's registration and its type in four letters
(`A21N`). With `aircraft.prair` on the card the device also knows what those
letters mean, and whose the flight is. The pages about a flight, which ◀ ▶
turn, then end with one about the aircraft: the name of the
type (*AIRBUS A-321neo*), the airline, the registration, how many engines of
which kind, the weight class (light, medium, heavy, super) and the address
the transponder is known by. What is not an ordinary aeroplane says so:
helicopter, seaplane, amphibian. With the file the page about the route can
also say when a flight that has just taken off will land: it knows whether
the aircraft is a jet or a turboprop, and so how fast it will cruise.

The airline is the one ICAO gave the callsign's three letters to, under the
name it is registered with: *Italia Trasporto Aereo* for ITA Airways. A
private aircraft, whose callsign is its registration, has none.

The file (0.25 MB) comes like the map: *Download data* on the device,
*Download onto the card* in the app, or by hand from the project's
[releases](https://github.com/njooobe/pocket-radar/releases). The device reads
it whole into memory when the card is mounted. To build it and publish it:

```sh
python3 tools/aircraft/build_aircraft.py        # makes out/aircraft.prair
tools/dev/data_list.py --tag aircraft-2026-12-07 --file aircraft.prair   # its line of the list, after the release
```

The data are the tables of types and of operators of the
[Mictronics aircraft database](https://github.com/Mictronics/aircraft-database),
made available under the
[ODC Attribution License](https://opendatacommons.org/licenses/by/1-0/). The
format is in [tools/aircraft/FORMAT.md](../tools/aircraft/FORMAT.md).

## The relief

With `relief.prrel` on the card the land of the map is no longer of one
colour: mountains and valleys show as if lit from the north-west, on the
built-in map and on the detailed one alike. *Map* in the menu then has one
more thing to choose, *Relief*: *Shaded* (as the device starts), *Tinted*
(shaded, and the high ground lighter) or *Off*; the app has the same choice
among the map's. Without the file the choice is not there, and the land is
drawn plain.

The file holds the whole world four times, for views from 600 to 75 km
across; its finest cells are 30 arc-seconds, a little less than a kilometre.
In the views closer than 75 km the same cells are stretched: the shape of a
valley is still there, a single hill is not.

The file (105 MB) comes like the map: *Download data* on the device, about
seven minutes over Wi-Fi; *Download onto the card* in the app; or by hand
from the project's [releases](https://github.com/njooobe/pocket-radar/releases).
The device reads a few kilobytes of it for each view. To build it and publish
it:

```sh
uv run tools/relief/build_relief.py             # makes out/relief.prrel (the first time it downloads 1.6 GB)
tools/dev/data_list.py --tag relief-2026-12-07 --file relief.prrel   # its line of the list, after the release
```

The heights are those of
[ETOPO 2022](https://www.ncei.noaa.gov/products/etopo-global-relief-model), the
global relief model of NOAA's National Centers for Environmental Information
(public domain; doi:10.25921/fd45-gt74). The format is in
[tools/relief/FORMAT.md](../tools/relief/FORMAT.md).

## Sending a file to the card from the computer

Besides the app, the computer can send a file: it passes it to the device over
the home Wi-Fi (they must be on the same network; USB only gives the order):

```sh
tools/dev/radarctl.py sd put out/basemap-card.prmap basemap.prmap
tools/dev/radarctl.py sd put firmware/build/pocket_radar.bin firmware.bin
```

The file arrives under another name and takes its real one only when it is
complete and its checksum matches: if the network drops halfway everything
stays as it was. The 30 MB map takes about a minute and a half, and the device
adopts it at once; at power-on it opens it in half a second. Alternatively,
copy the file into the `pocket-radar/` folder from the computer, with a card
reader.

## Updating the firmware from the card

With `pocket-radar/firmware.bin` on the card (it is the
`build/pocket_radar.bin` file the build produces, under that name), the menu
shows **Update** with the version found, and the app offers **Install**.
Choosing it, the device copies the firmware into the half of the memory it is
not using, checks it and restarts from there. If the new firmware does not get
as far as switching the interface on, at the next restart the previous one
comes back by itself, and that file is not offered again. During the
installation (about twenty seconds) do not switch it off.

From the computer: `tools/dev/radarctl.py update` says which copy of the
firmware is in use, whether the last one installed failed to start and whether
the card holds one to install; `update install` installs it.

Going back to the previous firmware can be tested: building with the
`PR_TEST_BAD_FIRMWARE` option (`idf.py menuconfig`, menu *Pocket Radar:
application*) gives a firmware that stops on purpose before declaring itself
working. Sent to the card and installed, it must vanish at the first restart
and leave the line `test firmware: stopping before the confirmation` in the
log. Then the option has to be removed.

## Commands

From the computer, with the board on USB:

```sh
tools/dev/radarctl.py sd          # the card's state, the map in use, the aircraft tables
tools/dev/radarctl.py sd ls       # the files in the folder
tools/dev/radarctl.py sd log      # the log's last lines
tools/dev/radarctl.py sd rm name  # removes a file from the folder
tools/dev/radarctl.py sd fetch url name [crc32]  # the device downloads a file into the folder, over its Wi-Fi
tools/dev/radarctl.py sd test [KB] # writes 4 MB (or that much) to the card, reads it back, compares
tools/dev/radarctl.py sd eject    # before pulling the card out while on
tools/dev/radarctl.py sd format yes  # erases the whole card and makes it FAT32 again
```

And without the app, with the fake phone on the computer (over Bluetooth, see
[tools/fakephone](../tools/fakephone/fakephone.py)):

```sh
uv run tools/fakephone/fakephone.py --card                     # what the card looks like
uv run tools/fakephone/fakephone.py --send-file out/basemap-card.prmap basemap.prmap
uv run tools/fakephone/fakephone.py --card-do format           # also eject, mount, install, cancel, delete NAME
```

If the card is pulled out while the device is on, the map goes back to the
built-in one; to take it back after putting it in again: *Mount* from the menu
or the app, or `sd mount`.

If downloads onto a card fail, or the card stops answering until it is taken
out and put back, `sd test` shows it without the network. The two causes met so
far are in the wiring: the card on the display's clock and data wires, and the
display module's jumper J1 left open
([hardware/wiring.md](../hardware/wiring.md#sd-card)).
