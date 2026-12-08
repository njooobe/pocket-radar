# Bluetooth LE protocol — version 1

**English** · [Italiano](ble-protocol.it.md)

How the device and the phone talk to each other. This is the source of truth:
the firmware implements it in `firmware/components/core/src/protocol.cpp`, the
Android app in `android/app/src/main/java/.../ble/Protocol.kt`, the fake phone
for tests in `tools/fakephone/fakephone.py`. Whoever changes one of the three
also updates this file.

## Roles

The device is the peripheral and advertises the name "Pocket Radar" and the
service UUID. The phone is the central: it connects, pairs and turns on the
notifications. One phone at a time.

On connection the device asks for the channel to be encrypted. The first time
it shows a six-digit code on the display, to be typed on the phone (passkey
pairing, LE Secure Connections); from then on encryption starts by itself.
Until the channel is encrypted and authenticated the device accepts no writes
and sends nothing.

## Service

| | UUID | Properties |
|---|---|---|
| Service | `7a1e0001-5c1d-4e8a-9b6f-2d3c4b5a6978` | |
| RX, phone to device | `7a1e0002-5c1d-4e8a-9b6f-2d3c4b5a6978` | write, write without response |
| TX, device to phone | `7a1e0003-5c1d-4e8a-9b6f-2d3c4b5a6978` | notify |

## Packets

A message can be longer than one write, so it travels in pieces. Every write
or notification is a packet:

| Byte | Contents |
|---|---|
| 0 | bit 0 = first piece of the message, bit 1 = last piece |
| 1… | a piece of the message, at most MTU − 4 bytes |

A short message fits in one packet with both bits. A packet with the "first"
bit always starts the message over: if the link drops halfway nothing is left
out of step. A message is at most 8192 bytes.

## Messages

The first byte is the type. Numbers are little-endian. Coordinates are degrees
multiplied by 100 000, in signed 32-bit integers. Texts are in fixed-length
fields, in UTF-8, padded with zeros (a character is never split). Whoever
receives a type it does not know ignores it; whoever receives a message longer
than expected ignores the extra bytes: this way future versions stay
compatible.

### Phone to device

**`0x01` Hello** — the first message after connecting.

| Offset | Type | Contents |
|---|---|---|
| 1 | u8 | protocol version (1) |
| 2 | u32 | current time, Unix seconds (0 = unknown) |
| 6 | i16 | time zone offset in minutes (for information) |

The device answers with Status, Config and View. Right after the first pairing
the channel may not be encrypted yet and the message is lost: the phone
repeats Hello every two seconds until it receives Status.

**`0x02` Traffic** — a piece of the snapshot of the aircraft.

| Offset | Type | Contents |
|---|---|---|
| 1 | u8 | bit 0 = first piece of the snapshot, bit 1 = last |
| 2 | u8 | number of aircraft in this message |
| 3 | 44 × n | aircraft |

A snapshot replaces the previous one: aircraft that do not appear are removed.
An empty snapshot is a message with both bits and zero aircraft. The device
keeps at most 800: when there are more, the phone sends the 800 nearest to the
center of the view.

Aircraft (44 bytes):

| Offset | Type | Contents |
|---|---|---|
| 0 | u32 | bits 0–23 ICAO address, bit 24 = non-ICAO address, bit 30 = track valid, bit 31 = on the ground |
| 4 | i32 | latitude |
| 8 | i32 | longitude |
| 12 | i16 | altitude in steps of 25 feet |
| 14 | u16 | ground speed, tenths of a knot |
| 16 | u16 | track, hundredths of a degree (0–35999) |
| 18 | i16 | vertical speed, feet per minute |
| 20 | u8 | ADS-B category (e.g. `0xA3`), 0 = unknown |
| 21 | u8 | age of the position, tenths of a second (255 = 25.5 s or more) |
| 22 | 4 | ICAO type (e.g. `A320`) |
| 26 | 8 | callsign |
| 34 | 9 | registration |
| 43 | u8 | the transponder's emergency code: 0 none, 1 = 7500, 2 = 7600, 3 = 7700 |

**`0x03` Route** — the answer to RouteReq.

| Offset | Type | Contents |
|---|---|---|
| 1 | u8 | bit 0: route found; bit 1: the airports' coordinates are valid |
| 2 | 8 | callsign |
| 10 | 4 | departure airport, IATA code |
| 14 | 4 | arrival airport, IATA code |
| 18 | 16 | departure city |
| 34 | 16 | arrival city |
| 50 | 16 | airline |
| 66 | i32 | latitude of the departure airport |
| 70 | i32 | longitude of the departure airport |
| 74 | i32 | latitude of the arrival airport |
| 78 | i32 | longitude of the arrival airport |

The device uses the coordinates to discard impossible routes: the databases
are indexed by callsign and sometimes return an old route. When the aircraft
cannot be between the two airports (a detour of more than 25 % plus 400 km)
the route is not shown. A message that stops at byte 65 is accepted as a route
without coordinates.

**`0x04` ConfigSet** — from byte 1 on, settings in TLV form (see below). The
device applies them, saves them and answers with Config.

**`0x05` ConfigGet** — no contents. The device answers with Config.

**`0x06` Location** — the phone's position.

| Offset | Type | Contents |
|---|---|---|
| 1 | i32 | latitude |
| 5 | i32 | longitude |

To be sent when View asks to follow the phone: at once, then at every
noticeable move.

**`0x07` FileBegin** — announces a file for the SD card (see "Files for the
card" below).

| Offset | Type | Contents |
|---|---|---|
| 1 | 16 | the file's name in the device's folder |
| 17 | u32 | size in bytes |
| 21 | u32 | CRC-32 of the whole file, zlib's |

**`0x08` FileData** — a piece of the announced file.

| Offset | Type | Contents |
|---|---|---|
| 1 | u32 | position of the first byte in the file |
| 5 | … | the file's bytes, up to the end of the message |

**`0x09` CardAsk** — a request about the card.

| Offset | Type | Contents |
|---|---|---|
| 1 | u8 | 0 = how is the card (answers CardInfo), 1 = stop the incoming file and throw away what arrived, 2 = delete the file `name`, 3 = format the card, 4 = stop using it (it can be taken out), 5 = look for the card again, 6 = install the firmware on the card (the device then restarts), 7 = download onto the card, over the device's own Wi-Fi, what the list of files has new (see "Files the device downloads") |
| 2 | 16 | the file's name, only for 2 |

After 2, 3, 4 and 5 the device sends CardInfo when it has finished. After 7 it
sends FileState for each file it downloads.

**`0x0A` RouteAlertsSet** — the rules of the route alerts: the device shows a
note when an aircraft in flight on a route they name comes within 10 km of the
user (the phone, while the map follows it; otherwise the middle of the map),
15 km while the display is off.
The device saves them and answers RouteAlerts.

| Offset | Type | Contents |
|---|---|---|
| 1 | u8 | bit 0 = the route alerts are on |
| 2 | u8 | how many rules follow (at most 4) |
| 3 | 26 × n | each: kind (u8: 0 = a city, flights from or to `from`; 1 = a route, flights from `from` to `to`), `from` (4: IATA code, 3 letters or digits), `to` (4, empty for a city), icon (u8: 0 = fly, 1 = plane, 2 = heart, 3 = star, 4 = house, 5 = suitcase), label (16: at most 8 characters, shown in capitals) |

A rule that cannot be read (a code that is not one, a route without its
second airport) is dropped; an unknown kind counts as a city, an unknown icon
as the fly.

### Device to phone

**`0x81` Status**

| Offset | Type | Contents |
|---|---|---|
| 1 | u8 | protocol version |
| 2 | 3 × u8 | firmware version: major, minor, patch |
| 5 | u8 | battery in percent, 255 = unknown |
| 6 | u8 | bit 0 = Wi-Fi connected, bit 1 = charging, bit 2 = map present, bit 3 = SD card readable, bit 4 = the map in use is the card's, bit 5 = the card holds a firmware to install, bit 6 = the firmware can play sounds, bit 7 = the device is about to switch Bluetooth off because the phone is not needed (see below) |

**`0x82` View** — what the device needs right now. Sent after Hello and at
every change.

| Offset | Type | Contents |
|---|---|---|
| 1 | i32 | latitude of the center |
| 5 | i32 | longitude of the center |
| 9 | u16 | radius to cover, nautical miles |
| 11 | u8 | interval between snapshots, seconds; 0 = send nothing (display off); 120 = the display is off but the route alerts watch: the center is the user, the radius 15 km, and the pace holds even when the view changes |
| 12 | u8 | bit 0 = aircraft from the phone are needed, bit 1 = the place is the phone: the device needs its position (the center is there, unless the map was moved with the keys) |

When bit 0 is off the device is downloading the aircraft by itself over Wi-Fi
and the phone must not send Traffic.

**`0x83` RouteReq** — bytes 1–8: the callsign whose route is needed.

**`0x84` Config** — from byte 1 on, every setting in TLV form, followed by the
names of the saved Wi-Fi networks (passwords never leave the device). Sent
after Hello, ConfigGet and ConfigSet, and whenever a setting changes on the
device (from its menu too): the app always edits the device's latest settings.

**`0x85` FileState** — how the file announced with FileBegin is going, or one
the device is downloading by itself.

| Offset | Type | Contents |
|---|---|---|
| 1 | 16 | the file's name |
| 17 | u32 | size |
| 21 | u32 | the next byte the device expects |
| 25 | u32 | bytes already written to the card |
| 29 | u32 | window: the phone may send up to "written + window"; 0 = the device is downloading this file by itself, the phone sends nothing |
| 33 | u8 | 0 = receiving, 1 = a piece is missing: resume from the next byte, 2 = done: the file is complete, checked and in place, 3 = the file that arrived does not have the announced checksum (thrown away), 4 = no card, 5 = card full, 6 = write error, 7 = invalid name, 8 = cancelled, 9 = card busy (a firmware being installed, a format, another download), 10 = no file being received, 11 = the device could not download it: the list of files, or the file, did not come |

**`0x86` CardInfo** — the SD card.

| Offset | Type | Contents |
|---|---|---|
| 1 | u8 | 0 = none, 1 = there but not FAT32 (it can be formatted), 2 = ready, 3 = ejected on request |
| 2 | u32 | size in MB (0 if not ready) |
| 6 | u32 | free space in MB, `0xFFFFFFFF` = not known |
| 10 | 16 | version of the firmware waiting on the card, empty if none |
| 26 | u8 | how many files follow (at most 10) |
| 27 | 20 × n | the folder's files: name (16), size (u32) |
| 27 + 20 × n | u8 | how many of the files this firmware downloads follow (at most 6); an older firmware ends the message before this byte |
| 28 + 20 × n | 27 × m | each: name on the card (16), the format of it this firmware reads (u16), size of the one on the card (u32, 0 = not there), its CRC-32 (u32), u8 with bit 0 = the CRC-32 is known (the device put the file there itself) |

**`0x87` RouteAlerts** — the rules of the route alerts, as in RouteAlertsSet.
Sent after Hello and RouteAlertsSet.

## Settings (TLV)

Every entry is `tag (u8)`, `length (u8)`, `value`. Unknown tags are skipped.
The same form is used to save the settings in the device's memory.

| Tag | Value | Meaning |
|---|---|---|
| 1 | u8 | brightness, 5–100 % |
| 2 | u16 | display off after n seconds without keys, 0 = never. Always sooner than the device switches off (tag 20): a time that is not is shortened by the device to the longest of its own choices that is (60, 120, 300, 600, 1200), or to never |
| 3 | u8 | refresh interval, 3–60 seconds |
| 4 | u8 | units: 0 aviation (km, knots, feet), 1 metric, 2 nautical |
| 5 | u8 | filter: 0 all, 1 airborne, 2 above 20 000 feet, 3 below 10 000 feet or on the ground |
| 6 | u8 | zoom, 0 (600 km) – 7 (5 km): 600, 300, 150, 75, 40, 20, 10, 5 km across. Firmware older than the two closest takes them as 5 |
| 7 | u8 | active place: index in the list, 255 = follow the phone |
| 8 | — | empties the list of places |
| 9 | i32, i32, text | adds a place: latitude, longitude, name (1–22 bytes of UTF-8, as long as a name on the map). No two places keep one name: the device gives the later one a number ("ROME 2"), cutting the name to make room for it |
| 10 | text | time zone as a POSIX string, e.g. `CET-1CEST,M3.5.0,M10.5.0/3` |
| 11 | u8 | volume of the sound alerts in percent; 0 = silent |
| 12 | u8 | alerts on, as bits: 1 = an aircraft passing close by, 2 = an aircraft in an emergency |
| 13 | u8 | Bluetooth: 0 = on only when the phone is needed, 1 = always on (as the device starts) |
| 14 | u16 | after how many seconds without keys the display light drops to half; 0 = never. Always sooner than the display goes off (tag 2) or, with a display that never does, than the device switches off (tag 20): a time that is not is shortened by the device to the longest of its own choices that is (30, 60, 120, 300), or to never |
| 15 | u8 | the device's language: 0 English, 1 Italian |
| 16 | — | empties the list of Wi-Fi networks |
| 17 | u8, text, text | adds a network: length of the name, name, password |
| 18 | text | name of a saved network (only in Config) |
| 19 | text | forgets the network with this name |
| 20 | u16 | the device switches itself off after n seconds without keys (the menu offers 300, 600, 900, 1200, 1800), 0 = never. |
| 21 | u8 | whose path the map draws: 0 = the selected aircraft's (as the device starts), 1 = that and a short tail for every other aircraft, 2 = that and, for the others, dots behind and a line ahead (radar style). An unknown value counts as 0 |
| 22 | u8 | the runways on the map: 0 = none, 1 = drawn, 2 = drawn, with a dotted line 5 NM long out of each end of the long ones (as the device starts). An unknown value counts as 2 |
| 23 | u8 | the shape of the land on the map, for a device whose SD card has the relief: 0 = not drawn, 1 = shaded, as lit from the north-west (as the device starts), 2 = shaded, and the high ground lighter. An unknown value counts as 1. A device without the relief keeps the value and draws the land plain |

Order matters: to replace the places, send 8, then a 9 for each place, then 7.
At most 6 places and 5 networks can be saved.

## Files for the card

The phone can write a file into the card's `pocket-radar/` folder: the
detailed map, a new firmware. Names are 1 to 16 characters among letters,
digits, dot, hyphen and underscore, and do not start with a dot: no name leads
out of the folder.

1. The phone sends **FileBegin** and waits for the answer.
2. The device gets the file ready and answers **FileState** "receiving", with
   the next byte it expects (0 for a new file) and the window.
3. The phone sends **FileData** from the byte given on, never going past
   "written + window". One FileData per packet is best: MTU − 9 bytes of file
   per piece.
4. Every time it writes a block to the card the device sends FileState with
   the bytes written: the window moves on.
5. When a piece arrives that does not follow the last one received (one got
   lost), the device discards the ones that follow and sends FileState
   "resume" **once**: the phone goes back to the next byte given. Pieces
   already received that arrive again are ignored.
6. When it has the whole file, the device checks the CRC-32 and only then gives
   it its name, replacing the one that was there: FileState "done". An
   interrupted or wrong file does not touch the old one.

If the link drops, the phone announces the same file again (same name, size
and checksum) and starts from the byte the device gives. A different file
announced in its place replaces it. If the phone receives no FileState for a
few seconds, it announces the file again: the device answers saying how far it
got. If the device restarted, it answers "no file being received" and the file
starts over; pieces left half-written on the card are removed at power-on.

## Files the device downloads

The detailed map is not inside the app or the firmware: it is attached to the
project's releases, and a short list says which files there are and where
(`data/files.txt` of the repository; its format is described in
`firmware/components/core/include/pr/data_list.h`). Each line has the name the
file has on the card, the version of its format, its size, its CRC-32 and its
address. A file may be there in more than one format: each firmware takes the
one it reads.

CardInfo ends with the files this firmware takes from the list and what the
card has of each. A file is the list's when it has the same size and, if the
device knows its CRC-32, the same CRC-32. When it is not, there are two ways to
bring it:

- **The device has Wi-Fi** (Status, bit 0): the phone sends CardAsk 7, and the
  device reads the list and downloads what it lacks. While a file comes it
  sends FileState once a second with window 0, status "receiving" and the
  bytes written; at the end, FileState with "done" or the reason it failed.
  With nothing to download it sends one FileState with an empty name and
  "done"; when the list did not come, one with an empty name and status 11.
  The same messages are sent when the download was asked from the device's
  own menu.
- **It has not**: the phone downloads the file at the list's address, checks
  its size and CRC-32, and sends it as any other file (above).

The device writes down the size and CRC-32 of every file that arrives whole,
either way, in `data.txt` in its folder on the card: that is how it tells, and
tells the phone, a file of the list from an older one of the same size.

## When Bluetooth rests

An open link, even an idle one, doubles what the device draws. For this
reason, when setting 13 is 0, the device keeps Bluetooth on only when the phone
is needed: when Wi-Fi brings no aircraft, when the map follows the phone and
its position has not yet arrived since Wi-Fi connected, while it shows a
pairing code or has the menu open, for three minutes after the last message
received and for five after switching on.

Before closing the link it sends a *Status* with bit 7 on. The phone has
nothing to do: it waits as when the device is out of range and connects again
as soon as it hears it. The notice only serves to tell the user "on its own"
instead of "looking for it".

## Who downloads the aircraft

The device uses its own Wi-Fi when it works, because that costs the phone
nothing; otherwise it asks the phone for the aircraft by turning on bit 0 of
View. The phone downloads the data from the same services as the device, with
the same rules (`opendata.adsb.fi`, with `api.adsb.lol` as the fallback: see
`firmware/components/core/include/pr/providers.h`) and the routes from
`api.adsbdb.com/v0/callsign/{callsign}`.
