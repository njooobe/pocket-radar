# Map format (`.prmap`), version 2

**English** · [Italiano](FORMAT.it.md)

A vector map of the world made to be read straight from flash, without loading
it into memory. `build_basemap.py` makes it,
`firmware/components/core/src/basemap.cpp` reads it. All numbers are
little-endian.

The script makes two maps in the same format:

| Command | File | Where it goes | What it holds |
|---|---|---|---|
| `build_basemap.py` | `out/basemap.prmap` (7 MB) | in flash (`idf.py basemap-flash`) | land, lakes, rivers, borders, urban areas; 7 300 cities, 5 300 airports, 61 000 runways |
| `build_basemap.py --card` | `out/basemap-card.prmap` (30 MB) | on the SD card, as `pocket-radar/basemap.prmap` | the same, plus a third level with roads, railways, 227 000 towns, 6 300 minor airfields, and the taxiways, aprons and terminals of the airports |

The two maps are identical down to views 150 km wide; the card's changes from
75 km down. A firmware that does not know the additions still reads the card's
map: it skips the elements it does not know.

## Header (32 bytes)

| Offset | Type | Contents |
|---|---|---|
| 0 | 4 characters | `PRBM` |
| 4 | u16 | version (2) |
| 6 | u16 | number of levels of detail |
| 8 | u32 | position of the list of cities |
| 12 | u32 | number of cities |
| 16 | u32 | position of the list of airports |
| 20 | u32 | number of airports |
| 24 | u32 | size of the file |
| 28 | u32 | reserved |

Then comes the table of levels (16 bytes each), from the least detailed:

| Type | Contents |
|---|---|
| u16 | side of a tile in hundredths of a degree (1000 = 10°) |
| u16 | columns (360° / side) |
| u16 | rows (180° / side) |
| u16 | options: bit 0 says that this level's tiles carry the names with them (see below); the other bits are reserved |
| u32 | minimum scale in meters per pixel: the reader uses the first level in the list whose threshold does not exceed the view's scale (the last has threshold 0) |
| u32 | position of the tile index |

In the flash map there are two levels: 10° tiles from the Natural Earth
1:50 000 000 data (for views from 2 km per pixel up) and 2° tiles from the
1:10 000 000 data. The card's map has a third one, with 1° tiles, used below
800 m per pixel (views from 75 km down): it is the only one with roads,
railways, names and the airports' ground.

## Index and tiles

A level's index has one 8-byte entry per tile, by rows from north to south
and, within each row, from west to east:

| Type | Contents |
|---|---|
| u32 | position of the tile's data |
| u32 | length of the data; bit 31 says the tile's background is land |

A tile that is all sea or all land has length zero. The data are a list of
elements:

| Type | Contents |
|---|---|
| u8 | type: 1 land, 2 urban area, 3 lake, 4 river, 5 border, 6 road, 7 railway, 8 town, 9 airfield, 10 runway, 11 taxiway, 12 apron, 13 terminal |
| u8 | importance: the lower the number, the more important the element |
| u16 | number of points *n* |
| n × (u16, u16) | points: x from west to east, y from north to south |

Coordinates are relative to the tile: 0 is the west (or north) edge, 65535 the
east (or south) edge. Land, urban areas, lakes, aprons and terminals are
closed rings, filled with the even-odd rule; rivers, borders, roads, railways
and taxiways are polylines.
Elements are in the tile in the order they are to be drawn.

Roads (type 6): importance is 0 for motorways and expressways, 1 for main
roads, 2 for the others. The device adds them as it zooms in: only motorways
at 75 km, all of them from 20 km.

Runways (type 10) are in the levels with tiles of 2° or less. Each is two
points, one end and the other. Bits 0-1 of the importance give the size: 0
from 2400 m, 1 from 1200 m, 2 shorter. A runway that crosses a tile's edge is
in both tiles, cut there: bit 6 says that the first point is an end of the
runway itself, bit 7 says it of the second. The device draws the dotted lines
of the approach only out of such ends, and only for size 0. It adds runways as
it zooms in: size 0 at 150 km, size 1 at 75 km, all of them from 40 km.

Bits 2-5 give the runway's width in steps of 5 m, from 1 (5 m) to 15 (75 m or
more); 0 when the sources do not say it. In the two closest views (10 and
5 km) the device draws a runway as wide as it is, and takes one of unknown
width to be 45, 30 or 18 m wide by its size. A firmware older than these bits
reads the size alone.

Taxiways (type 11), aprons (type 12) and terminals (type 13) are only in the
card's most detailed level, with points every 5 m or so. Their importance is
0. The device draws the aprons from the 10 km view, the taxiways and the
terminals in the 5 km one, and none of them when the runways are switched
off. A firmware that does not know them skips them.

### Names inside the tiles

In levels with option bit 0, towns (type 8) and minor airfields (type 9) are
in the tile that holds them, after the geometry and from the most important to
the least. They use the same header as the other elements: the first "point"
is the position, the following ones are the text, four bytes per point, padded
with zeros (at most 48 bytes).

| Type | Importance | Text |
|---|---|---|
| 8 town | from 0 (metropolis) to 255 (population unknown): 255 − 14.2 · ln(population + 1) | the names (see below), already shortened to 18 characters |
| 9 airfield | 6 medium airport without an IATA code, 9 small with an IATA code, 10 small with only an ICAO code | the code (3 or 4 characters) |

This way the names arrive with the tile, which has to be read anyway to draw
the land: from an SD card they cost no extra read. When the view uses a level
with names, the device takes the towns only from there (the general list at
the end of the file would repeat them) and adds the airfields to the airports
of the general list. Each tile carries at most 800 towns, the most populous.

## Cities and airports

Two lists at the end of the file, ordered from the most important to the least
(lower number = more important). At each zoom the reader shows only those
within a threshold: it stops at the first one past the threshold, or when the
screen has enough labels. So the order matters. The device places the two
lists as one queue, a city before an airport of the same rank: next to each
other only one of them fits.

City (56 bytes): `i32` latitude × 100 000, `i32` longitude × 100 000, `u8`
importance, `u8` reserved, 46 bytes with the names (see below) padded with
zeros.

Airport (16 bytes): `i32` latitude, `i32` longitude, `u8` importance, 3-character
IATA code, 4-character ICAO code. When the IATA code is empty the device
writes the ICAO one.

## Names

A place has its English name, in UTF-8 and in capitals, at most 22 bytes. When
it has another name in Italian (MUNICH, MONACO DI BAVIERA) a zero and the
Italian name follow, with the same limit. The device writes the name of the
chosen language, or the English one when the place has no other; a name over
22 bytes is not written. Two names that differ only in their accents are the
same name. They come from Natural Earth's `name_en` and `name_it` fields; towns
Natural Earth does not know have only their GeoNames name.

## Reading from the card

From flash the map is read at no cost; from the card every access to the file
weighs (about half a megabyte a second). `FileMapSource` keeps in memory the
lists of cities and airports and the first level's index (325 KB, read on
opening) and remembers the tiles just used. Drawing a view never seen before
costs 2 to 7 reads, under 70 KB, at any zoom: `pr_sim --card` measures it.

## Adding detail

The reader skips the element types it does not know and the levels are listed
in the file (at most four), so a richer map (a finer level, a single
high-resolution region, a new element type) needs only a change to the script:
`CARD_LODS` in `build_basemap.py` describes the card's map.

## Data sources

- [Natural Earth](https://www.naturalearthdata.com), public domain: land,
  water, borders, urban areas, cities, roads, railways.
- [OpenStreetMap](https://www.openstreetmap.org), © OpenStreetMap
  contributors, [Open Database License](https://opendatacommons.org/licenses/odbl/1-0/): the runways (59 000) and,
  in the card's map, taxiways, aprons and terminals. `osm_airports.py` asks
  [QLever](https://qlever.dev/osm-planet)'s copy of OpenStreetMap for them,
  the whole world in one request, and keeps the answer in `cache/`. A runway
  drawn in pieces is put together; disused ones and those on water are left
  out. Whoever distributes a map made with these data must
  [credit OpenStreetMap](https://www.openstreetmap.org/copyright), and the map's data stay under the same
  license: both maps are offered under it.
- [OurAirports](https://ourairports.com/data/), public domain: airports, and
  the runways OpenStreetMap does not have, among those whose two ends
  OurAirports knows (1 500). Closed runways, water runways and those whose
  ends do not agree with the length given are left out.
- [GeoNames](https://www.geonames.org), licensed
  [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/): the towns of the
  card's map (`cities500`). Whoever distributes that map must credit GeoNames.
