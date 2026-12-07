# The SD card

**English** · [Italiano](sd-card.it.md)

The slot on the back of the display is optional: without a card the device
works just the same. With a **FAT32** card in it (wiring in
[hardware/wiring.md](../hardware/wiring.md)) it uses what it finds in the
`pocket-radar/` folder:

| File | What it is for |
|---|---|
| `basemap.prmap` | a map in place of the built-in one (same format, it can be larger and more detailed) |
| `firmware.bin` | a new firmware to install: the menu shows an *Update* item |
| `log.txt` | the firmware's warnings with date and time: it stays after switching off. Past 256 KB it becomes `log.old` |

The device creates the folder and the log. The card is managed from three
places: the app (which can also put the map and the firmware back on it), the
device's menu, and the computer.

## From the app

With the device connected, the **SD card** section says how big the card is,
how much space is left and which files are on it, and lets you:

- **copy the detailed map** and **the firmware** the app carries: with a new or
  freshly formatted card everything is put back as it was, without a
  computer. The 22 MB map takes 7–8 minutes over Bluetooth, the firmware half
  a minute; meanwhile the device keeps showing the aircraft, the app's
  notification says how far along it is, and a line under the display's top
  bar does the same. When the device has Wi-Fi, the section points to the
  quicker way for the map: *Download map* in the device's menu (below), a
  minute and a half;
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

The app carries the map and the firmware only if they were there when it was
built (`out/basemap-card.prmap`, see below, and
`firmware/build/pocket_radar.bin`); otherwise the section just shows the card.
The firmware is offered only when its version differs from the device's.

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
- **Download map**, with Wi-Fi: the device downloads the detailed map (below)
  onto the card, in about ninety seconds, and starts using it. A line shows
  how far it got, then how it ended (*Map updated* or *Download failed*),
  until you leave the screen. Meanwhile the device can be used: a note tells
  the end wherever you are. If the file does not arrive whole, or its
  checksum does not match, the map already on the card stays.

The *Info* item tells whether the card is seen and which map is in use.

## The detailed map

The built-in map (6 MB) stops at coasts, borders, rivers, the main cities and
the airports with scheduled flights. The one for the card (22 MB) adds, from
the 75 km view down, **main roads, railways, 227 000 towns and 6 300 minor
airfields**.

A ready-made copy is attached to the project's releases, as
[the map of 6 December 2026](https://github.com/njooobe/pocket-radar/releases/tag/map-2026-12-06). The device downloads
it by itself over its Wi-Fi, in about ninety seconds: from its menu (*Download
map*, above; the address and the checksum are in menuconfig, *Pocket Radar:
application*) or from the computer:

```sh
tools/dev/radarctl.py sd fetch https://github.com/njooobe/pocket-radar/releases/download/map-2026-12-06/basemap.prmap basemap.prmap aa76d01e
```

The last word is the file's checksum: if what arrives does not match it, the
old map stays. Otherwise download `basemap.prmap` from that page and copy it
into the card's `pocket-radar/` folder, with a card reader or with `sd put`
(below). To build it yourself:

```sh
uv run tools/basemap/build_basemap.py --card     # makes out/basemap-card.prmap
```

The town names come from [GeoNames](https://www.geonames.org/) (CC BY 4.0
license); the rest from Natural Earth and OurAirports, like the built-in map.

## Sending a file to the card from the computer

Besides the app, the computer can send a file: it passes it to the device over
the home Wi-Fi (they must be on the same network; USB only gives the order):

```sh
tools/dev/radarctl.py sd put out/basemap-card.prmap basemap.prmap
tools/dev/radarctl.py sd put firmware/build/pocket_radar.bin firmware.bin
```

The file arrives under another name and takes its real one only when it is
complete and its checksum matches: if the network drops halfway everything
stays as it was. The 22 MB map takes about seventy seconds, and the device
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
tools/dev/radarctl.py sd          # the card's state and the map in use
tools/dev/radarctl.py sd ls       # the files in the folder
tools/dev/radarctl.py sd log      # the log's last lines
tools/dev/radarctl.py sd rm name  # removes a file from the folder
tools/dev/radarctl.py sd fetch url name [crc32]  # the device downloads a file into the folder, over its Wi-Fi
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
