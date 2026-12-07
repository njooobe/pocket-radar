#!/usr/bin/env python3
"""Writes data/files.txt: the list of the files the device and the app download
(its format: firmware/components/core/include/pr/data_list.h).

  tools/dev/data_list.py --tag map-2026-12-07    the list for the files built here,
                                                 as attached to that release
  tools/dev/data_list.py --tag aircraft-2026-12-07 --file aircraft.prair
                                                 the same for that file only: the
                                                 others stay as the list has them
  tools/dev/data_list.py --check                 the list as it is: every line
                                                 well formed, and equal to the
                                                 file built here when there is one

The files themselves go on the release by hand (docs/sd-card.md says how): the
list is pushed after them, since devices read it from the main branch.
"""
import argparse
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LIST = ROOT / "data" / "files.txt"
RELEASES = "https://github.com/njooobe/pocket-radar/releases/download"
# name on the card, the file built here.
FILES = [("basemap.prmap", ROOT / "out" / "basemap-card.prmap"), ("aircraft.prair", ROOT / "out" / "aircraft.prair"),
         ("relief.prrel", ROOT / "out" / "relief.prrel")]
MAGIC = {"basemap.prmap": b"PRBM", "aircraft.prair": b"PRAC", "relief.prrel": b"PRRL"}  # each is followed by the format's version
HEADER = """pocket-radar-data 1
# The files the device keeps on its SD card, for the device and the app to
# download: see docs/sd-card.md. Written by tools/dev/data_list.py.
# name format size crc32 url
"""


def describe(name: str, path: Path) -> tuple[int, int, int]:
    data = path.read_bytes()
    if data[:4] != MAGIC[name]:
        raise SystemExit(f"{path.relative_to(ROOT)} is not what {name} must be")
    return struct.unpack_from("<H", data, 4)[0], len(data), zlib.crc32(data)


def parse(text: str) -> list[tuple[str, int, int, int, str]]:
    lines = text.splitlines()
    if not lines or lines[0].split() != ["pocket-radar-data", "1"]:
        raise SystemExit(f"{LIST.relative_to(ROOT)}: the first line must be 'pocket-radar-data 1'")
    out = []
    for n, line in enumerate(lines[1:], 2):
        if not line.strip() or line.startswith("#"):
            continue
        w = line.split()
        if len(w) < 5 or len(w[3]) != 8 or not w[4].startswith("https://") or len(w[0]) > 16 or len(w[4]) > 159:
            raise SystemExit(f"{LIST.relative_to(ROOT)}:{n}: not 'name format size crc32 url'")
        out.append((w[0], int(w[1]), int(w[2]), int(w[3], 16), w[4]))
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--tag", help="the release the files are attached to")
    ap.add_argument("--file", action="append", choices=[name for name, _ in FILES],
                    help="with --tag: only this file (may be repeated); the others keep their lines")
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    if args.check:
        entries = parse(LIST.read_text(encoding="utf-8"))
        if not entries:
            raise SystemExit("the list has no files")
        for name, path in FILES:
            mine = [e for e in entries if e[0] == name]
            if not mine:
                # A file enters the list last, after the code that reads it and the release that holds it.
                print(f"note: the list has no {name} (its release is still to come?)")
            elif path.exists():
                fmt, size, crc = describe(name, path)
                if not any(e[1:4] == (fmt, size, crc) for e in mine):
                    print(f"note: {path.relative_to(ROOT)} is not the {name} of the list (a newer build?)")
        print(f"data list: {len(entries)} file(s), well formed")
        return 0
    if not args.tag:
        ap.error("--tag or --check")
    lines = [HEADER]
    kept = parse(LIST.read_text(encoding="utf-8")) if args.file and LIST.exists() else []
    for name, path in FILES:
        if args.file and name not in args.file:
            lines += [f"{e[0]} {e[1]} {e[2]} {e[3]:08x} {e[4]}\n" for e in kept if e[0] == name]
            continue
        if not path.exists():
            raise SystemExit(f"missing {path.relative_to(ROOT)}")
        fmt, size, crc = describe(name, path)
        lines.append(f"{name} {fmt} {size} {crc:08x} {RELEASES}/{args.tag}/{name}\n")
    LIST.parent.mkdir(exist_ok=True)
    LIST.write_text("".join(lines), encoding="utf-8")
    print(LIST.read_text(encoding="utf-8"), end="")
    return 0


if __name__ == "__main__":
    sys.exit(main())
