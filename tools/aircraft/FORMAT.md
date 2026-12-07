# The aircraft tables (.prair)

**English** · [Italiano](FORMAT.it.md)

`pocket-radar/aircraft.prair` on the SD card tells the device what a type of
aircraft is and whose a callsign is. The traffic already says each aircraft's
registration and its type as ICAO writes it (`A21N`); the tables turn that
into a name (*AIRBUS A-321neo*), the engines and the weight, and the three
letters a flight's callsign starts with (`ITY894`) into the airline.

[`build_aircraft.py`](build_aircraft.py) writes the file; the reader is
[`aircraft_info.cpp`](../../firmware/components/core/src/aircraft_info.cpp).
The device holds the whole file in memory: it is a quarter of a megabyte.

All numbers are little-endian. Offsets count from the start of the file.

## Header (36 bytes)

| Offset | Size | What |
|---|---|---|
| 0 | 4 | `PRAC` |
| 4 | 2 | version of the format: 1 |
| 6 | 2 | 0 |
| 8 | 4 | number of types |
| 12 | 4 | offset of the types |
| 16 | 4 | number of operators |
| 20 | 4 | offset of the operators |
| 24 | 4 | offset of the names |
| 28 | 4 | size of the names |
| 32 | 4 | version of the source database, for whoever reads the file |

A reader refuses a file with another version, or whose tables or names do
not lie inside it.

## Types (12 bytes each)

Sorted by designator, as bytes: a reader finds one by halving.

| Offset | Size | What |
|---|---|---|
| 0 | 4 | ICAO type designator, followed by zeros when shorter (`A1`) |
| 4 | 1 | kind: `L` landplane, `S` seaplane, `A` amphibian, `H` helicopter, `G` gyrocopter, `T` tiltrotor |
| 5 | 1 | engines: `0`–`8`, or `C` for two coupled to one propeller |
| 6 | 1 | kind of engine: `J` jet, `T` turboprop or turboshaft, `P` piston, `E` electric, `R` rocket |
| 7 | 1 | wake turbulence category: `L` light, `M` medium, `H` heavy, `J` super |
| 8 | 4 | the name: offset among the names |

A zero in place of a letter says "not known". Letters a reader does not know
are to be treated the same way.

## Operators (8 bytes each)

Sorted by the three letters.

| Offset | Size | What |
|---|---|---|
| 0 | 3 | the ICAO designator of the airline: what its flights' callsigns start with |
| 3 | 1 | 0 |
| 4 | 4 | the name: offset among the names |

## Names

UTF-8 texts, each ending with a zero, one after the other. The first byte is
a zero: offset 0 is "no name". The last byte is a zero too. Equal names are
there once. The texts are in Latin-1 letters only, which is what the device's
font draws.

## The data

The types and the operators come from the
[Mictronics aircraft database](https://github.com/Mictronics/aircraft-database),
made available under the
[Open Database Commons Attribution License (ODC-By) 1.0](https://opendatacommons.org/licenses/by/1-0/).
Its list of single aircraft (registration and type by address) is not used:
the traffic services already send both.
