#!/usr/bin/env python3
"""Builds the device's aircraft tables (.prair): what each type of aircraft is,
and whose callsign is whose.

Usage:  python3 tools/aircraft/build_aircraft.py [--out out/aircraft.prair]

The traffic the device receives already says each aircraft's registration and
its type as four letters (A21N). These tables turn the four letters into a name
(AIRBUS A-321neo), how many engines of which kind and how heavy; and the three
letters a flight's callsign starts with (ITY894) into the airline.

Source data, downloaded on the first run into tools/aircraft/cache/:
  - Mictronics aircraft database (https://github.com/Mictronics/aircraft-database),
    Open Database Commons Attribution License (ODC-By) 1.0: its tables of
    types and of operators. Its list of single aircraft is not used.

The file goes on the SD card as pocket-radar/aircraft.prair. Its format is
described in tools/aircraft/FORMAT.md.
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
import unicodedata
import urllib.request
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
CACHE = HERE / "cache"
SOURCE_URL = "https://github.com/Mictronics/aircraft-database/raw/refs/heads/main/indexedDB.zip"

MAGIC = b"PRAC"
VERSION = 1
HEADER = struct.Struct("<4sHHIIIIIII")  # magic, version, 0, types, their offset, operators, their offset, text offset, text size, source version
TYPE = struct.Struct("<4s4sI")          # designator, description (kind, engines, engine kind, weight), name
OPERATOR = struct.Struct("<3sxI")       # callsign prefix, name
KINDS = "LSAHGT"     # landplane, seaplane, amphibian, helicopter, gyrocopter, tiltrotor
ENGINES = "012345678C"  # C: two engines coupled to one propeller
ENGINE_KINDS = "JTPER"  # jet, turboprop or turboshaft, piston, electric, rocket
WEIGHTS = "LMHJ"     # wake turbulence category: light, medium, heavy, super

# Names the source has with letters lost on the way.
REPAIRS = {"Alitalia SocietÂ¿ Aerea Italiana": "Alitalia Società Aerea Italiana"}


def log(msg: str) -> None:
    print(msg, file=sys.stderr, flush=True)


def fetch(url: str, name: str) -> Path:
    CACHE.mkdir(parents=True, exist_ok=True)
    path = CACHE / name
    if not path.exists():
        log(f"downloading {name} ...")
        req = urllib.request.Request(url, headers={"User-Agent": "pocket-radar-aircraft"})
        with urllib.request.urlopen(req, timeout=120) as r, open(path, "wb") as f:
            while chunk := r.read(1 << 16):
                f.write(chunk)
    return path


def drawable(text: str) -> str:
    """A name the device's font can draw: Latin-1, without control characters, single spaces."""
    text = REPAIRS.get(text, text)
    out = []
    for ch in text:
        if ord(ch) > 255:  # no glyph: the letter without its mark, or nothing
            ch = "".join(c for c in unicodedata.normalize("NFKD", ch) if ord(c) < 128)
        out.append(ch if ch.isprintable() else " ")
    return " ".join("".join(out).split())


class Text:
    """The names, one after the other, each ending with a zero; equal ones are stored once."""

    def __init__(self) -> None:
        self.data = bytearray(b"\0")  # offset 0: no name
        self.at: dict[str, int] = {"": 0}

    def add(self, text: str) -> int:
        if text not in self.at:
            self.at[text] = len(self.data)
            self.data += text.encode("utf-8") + b"\0"
        return self.at[text]


def one_of(ch: str, allowed: str) -> bytes:
    return ch.encode("ascii") if ch and ch in allowed else b"\0"


def build(source: Path) -> bytes:
    with zipfile.ZipFile(source) as z:
        types = json.loads(z.read("types.json"))
        operators = json.loads(z.read("operators.json"))
        version = int(json.loads(z.read("dbversion.json")).get("version", 0))
    text = Text()

    type_rows = []
    for code, row in sorted(types.items()):
        name, desc, weight = (list(row) + ["", "", ""])[:3]
        if not (2 <= len(code) <= 4 and code.isascii() and code.isalnum() and code == code.upper()):
            continue
        desc = (desc + "   ")[:3]
        what = one_of(desc[0], KINDS) + one_of(desc[1], ENGINES) + one_of(desc[2], ENGINE_KINDS) + one_of(weight, WEIGHTS)
        type_rows.append(TYPE.pack(code.encode("ascii"), what, text.add(drawable(name))))

    operator_rows = []
    for code, row in sorted(operators.items()):
        # A flight's callsign starts with the three letters ICAO gave its airline.
        if not (len(code) == 3 and code.isascii() and code.isalpha() and code == code.upper()):
            continue
        name = drawable(row[0]) if row else ""
        if name:
            operator_rows.append(OPERATOR.pack(code.encode("ascii"), text.add(name)))

    types_at = HEADER.size
    operators_at = types_at + TYPE.size * len(type_rows)
    text_at = operators_at + OPERATOR.size * len(operator_rows)
    header = HEADER.pack(MAGIC, VERSION, 0, len(type_rows), types_at, len(operator_rows), operators_at, text_at,
                         len(text.data), version)
    log(f"types: {len(type_rows)}, operators: {len(operator_rows)}, names: {len(text.data) / 1024:.0f} KB "
        f"(source version {version})")
    return header + b"".join(type_rows) + b"".join(operator_rows) + bytes(text.data)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", type=Path, default=ROOT / "out" / "aircraft.prair")
    ap.add_argument("--source", type=Path, help="the database's indexedDB.zip, instead of downloading it")
    args = ap.parse_args()
    data = build(args.source or fetch(SOURCE_URL, "indexedDB.zip"))
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(data)
    log(f"wrote {args.out}: {len(data) / 1024:.0f} KB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
