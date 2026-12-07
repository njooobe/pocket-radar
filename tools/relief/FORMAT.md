# The relief (.prrel)

**English** · [Italiano](FORMAT.it.md)

`pocket-radar/relief.prrel` on the SD card tells the device the shape of the
land: with it the map shades its mountains and valleys, as if lit from the
north-west, and can make the high ground lighter. The file does not hold
heights in metres: for every cell of a grid of the world it holds what the map
needs to colour a pixel, already worked out, in one byte.

[`build_relief.py`](build_relief.py) writes the file from the ETOPO 2022
elevation of the world; the reader is
[`relief.cpp`](../../firmware/components/core/src/relief.cpp). The device reads
a few tiles for each view, as it does with the map.

All numbers are little-endian. Offsets count from the start of the file.

## Header (12 bytes)

| Offset | Size | What |
|---|---|---|
| 0 | 4 | `PRRL` |
| 4 | 2 | version of the format: 1 |
| 6 | 2 | number of levels (at most 6) |
| 8 | 2 | cells along the side of a tile (8 to 128; the builder uses 60) |
| 10 | 2 | 0 |

## Levels (16 bytes each, right after the header)

A level is a grid of the whole world, from 90° N and 180° W, by rows towards
the south and, in a row, towards the east. The levels go from the coarsest to
the finest; a view of the map takes the coarsest whose cells are no larger
than 1.6 pixels, or the finest when none is.

| Offset | Size | What |
|---|---|---|
| 0 | 2 | cells to a degree |
| 2 | 2 | 0 |
| 4 | 4 | tiles across: 360 × cells to a degree ÷ cells along a tile |
| 8 | 4 | tiles down: 180 × cells to a degree ÷ cells along a tile |
| 12 | 4 | offset of the level's index |

The builder writes four levels:

| Cells to a degree | A cell is | For the views |
|---|---|---|
| 15 | 240 arc-seconds, about 7 km | 600 km across |
| 30 | 120 arc-seconds, about 3.7 km | 300 km |
| 60 | 60 arc-seconds, about 1.9 km | 150 km |
| 120 | 30 arc-seconds, about 0.9 km | 75 km and closer |

## Index (6 bytes a tile)

One entry for each tile of the level, by rows from the north, and in a row
from 180° W.

| Offset | Size | What |
|---|---|---|
| 0 | 4 | offset of the tile |
| 4 | 2 | its length in bytes; 0 = the tile is left out: nothing but sea, or land that is flat and low |

## Tile

A raw deflate stream (RFC 1951, with no zlib or gzip header) that inflates to
one byte for each cell of the tile, by rows from the north.

| Bits | What |
|---|---|
| 0–3 | the shade, a signed number from −8 to 7: 0 for flat ground, more for a slope that faces the light (from the north-west, 45° above the horizon), less for one that faces away |
| 4–7 | the height, from 0 to 15: 15 × √(metres ÷ 4000), so that the steps are closer together low down, where most of the land is; 15 from 4000 m up |

The sea, and the land below it, count as height 0. The shade is worked out
from the slope between a cell's neighbours, with the heights multiplied first
(5 times in the coarsest level, 3.5, 2.5 and 1.8 in the others): averaged over
large cells the land gets gentler, and without that mountains would fade in
the wide views.

## Sizes

The world's relief is 105 MB, of which 74 MB are the finest level: 133 000
tiles, of 0.8 KB on average and never more than 3.3 KB. A view of the map
needs a handful of them: from one, in the closest views, to about twenty.
