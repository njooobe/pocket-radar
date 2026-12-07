#!/usr/bin/env python3
# /// script
# requires-python = ">=3.10"
# dependencies = ["numpy", "rasterio"]
# ///
"""Builds the relief the device shades its map with (.prrel).

Usage:  uv run tools/relief/build_relief.py [--out out/relief.prrel]

The file goes on the SD card as pocket-radar/relief.prrel: for every cell of a
grid of the world it says how the light from the north-west falls on the
ground there, and how high the ground is. Four grids, of 240, 120, 60 and 30
arc-seconds a cell: each view of the map takes the one whose cells are about
a pixel.

Source data, downloaded on the first run into tools/relief/cache/ (1.6 GB):
  - ETOPO 2022, the 30 arc-second surface elevation (NOAA National Centers for
    Environmental Information, public domain; doi:10.25921/fd45-gt74)

The file format is described in tools/relief/FORMAT.md.
"""
from __future__ import annotations

import argparse
import struct
import sys
import time
import urllib.request
import zlib
from pathlib import Path

import numpy as np
import rasterio
from rasterio.windows import Window

ROOT = Path(__file__).resolve().parents[2]
CACHE = Path(__file__).resolve().parent / "cache"
ETOPO = ("https://www.ngdc.noaa.gov/mgg/global/relief/ETOPO2022/data/30s/30s_surface_elev_gtif/"
         "ETOPO_2022_v1_30s_N90W180_surface.tif")

VERSION = 1
TILE = 60         # cells along a tile's side
FINE = 120        # cells to a degree of the source: 30 arc-seconds
# The levels, in cells to a degree, each with how many times steeper than it is
# the ground is taken to be. Averaged over larger cells the land gets gentler:
# the coarser the level, the more it is exaggerated, so that mountains look
# like mountains in every view.
LEVELS = {15: 5.0, 30: 3.5, 60: 2.5, 120: 1.8}
BAND = 8 * FINE   # rows of the source read at a time: 8 degrees, whole tiles at every level
MARGIN = FINE // min(LEVELS)  # rows and columns around a band: a cell of the coarsest level
METRES_A_DEGREE = 111_195.0
TOP_M = 4000.0    # the height, and anything above, that has the highest of the 16 steps
SHADE_STEPS = 40  # steps of shade from a slope in full light to one that gets none


def fetch(url: str, name: str) -> Path:
    CACHE.mkdir(parents=True, exist_ok=True)
    path = CACHE / name
    if not path.exists():
        print(f"downloading {name} (1.6 GB) ...", file=sys.stderr)
        part = path.with_suffix(".part")
        req = urllib.request.Request(url, headers={"User-Agent": "pocket-radar-relief"})
        with urllib.request.urlopen(req, timeout=120) as r, open(part, "wb") as f:
            while chunk := r.read(1 << 20):
                f.write(chunk)
        part.rename(path)
    return path


def cells(z: np.ndarray, lat_top: float, per_deg: int, steeper: float) -> np.ndarray:
    """One byte a cell from a grid of metres that has one cell more all round:
    the shade in the low four bits (-8 to 7, 0 for flat ground), the height in
    the high four (0 to 15)."""
    lats = lat_top - (np.arange(z.shape[0]) - 0.5) / per_deg
    dy = METRES_A_DEGREE / per_deg
    dx = dy * np.maximum(np.cos(np.radians(lats)), 0.05)[:, None]
    east = (z[1:-1, 2:] - z[1:-1, :-2]) / (2 * dx[1:-1]) * steeper
    north = (z[:-2, 1:-1] - z[2:, 1:-1]) / (2 * dy) * steeper
    # The light comes from the north-west, 45 degrees up: how much of it a
    # slope takes, less what flat ground takes.
    flat = 0.5 ** 0.5
    light = (0.5 * east - 0.5 * north + flat) / np.sqrt(east * east + north * north + 1)
    shade = np.clip(np.round((light - flat) * SHADE_STEPS), -8, 7).astype(np.int8)
    # The steps of height are closer together low down, where most of the land is.
    high = np.clip(np.round(np.sqrt(z[1:-1, 1:-1] / TOP_M) * 15), 0, 15).astype(np.uint8)
    return (high << 4) | (shade.astype(np.uint8) & 15)


def build(source: Path) -> tuple[bytes, dict[int, dict[tuple[int, int], bytes]]]:
    tiles: dict[int, dict[tuple[int, int], bytes]] = {p: {} for p in LEVELS}  # (row, column) of a tile -> its bytes
    with rasterio.open(source) as ds:
        if (ds.width, ds.height) != (360 * FINE, 180 * FINE) or abs(ds.transform.c + 180) > 1e-6 or abs(ds.transform.f - 90) > 1e-6:
            raise SystemExit(f"{source.name} is not the world at 30 arc-seconds from 90 N, 180 W")
        started = time.time()
        for r0 in range(0, 180 * FINE, BAND):
            ra, rb = max(0, r0 - MARGIN), min(180 * FINE, r0 + BAND + MARGIN)
            z = np.maximum(ds.read(1, window=Window(0, ra, ds.width, rb - ra)).astype(np.float32), 0)  # the sea floor is not relief
            if ra > r0 - MARGIN:  # past a pole: the same again
                z = np.vstack([np.repeat(z[:1], MARGIN, 0), z])
            if rb < r0 + BAND + MARGIN:
                z = np.vstack([z, np.repeat(z[-1:], MARGIN, 0)])
            z = np.hstack([z[:, -MARGIN:], z, z[:, :MARGIN]])  # round the world
            for per_deg, steeper in LEVELS.items():
                f = FINE // per_deg  # cells of the source along a cell of this level
                level = z.reshape(z.shape[0] // f, f, z.shape[1] // f, f).mean(axis=(1, 3)) if f > 1 else z
                k = MARGIN // f - 1  # all but one of the cells around go
                level = level[k: level.shape[0] - k, k: level.shape[1] - k]
                grid = cells(level, 90 - r0 / FINE, per_deg, steeper)
                first = (r0 // f) // TILE
                for j in range(grid.shape[0] // TILE):
                    rows = grid[j * TILE:(j + 1) * TILE]
                    if not rows.any():
                        continue
                    for i in range(grid.shape[1] // TILE):
                        tile = rows[:, i * TILE:(i + 1) * TILE]
                        if not tile.any():  # flat and low, or sea: left out
                            continue
                        c = zlib.compressobj(9, zlib.DEFLATED, -15)
                        tiles[per_deg][(first + j, i)] = c.compress(np.ascontiguousarray(tile).tobytes()) + c.flush()
            print(f"\r{min(180, (r0 + BAND) // FINE)} of 180 degrees, {time.time() - started:.0f} s", end="", file=sys.stderr)
    print(file=sys.stderr)

    # The file: header, levels, an index for each level, the tiles.
    at = 12 + 16 * len(LEVELS)
    out = bytearray(struct.pack("<4sHHHH", b"PRRL", VERSION, len(LEVELS), TILE, 0))
    for per_deg in LEVELS:
        cols, rows = 360 * per_deg // TILE, 180 * per_deg // TILE
        out += struct.pack("<HHIII", per_deg, 0, cols, rows, at)
        at += cols * rows * 6
    data = bytearray()
    for per_deg in LEVELS:
        for ty in range(180 * per_deg // TILE):
            for tx in range(360 * per_deg // TILE):
                tile = tiles[per_deg].get((ty, tx))
                if tile is None:
                    out += struct.pack("<IH", 0, 0)
                    continue
                if len(tile) > 0xFFFF:
                    raise SystemExit("a tile too large for its index")
                out += struct.pack("<IH", at + len(data), len(tile))
                data += tile
    if at + len(data) > 0xFFFFFFFF:
        raise SystemExit("more than the positions of the index can say")
    return bytes(out + data), tiles


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--out", default=str(ROOT / "out" / "relief.prrel"))
    args = ap.parse_args()
    data, tiles = build(fetch(ETOPO, ETOPO.rsplit("/", 1)[1]))
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(data)
    print(f"{out}: {len(data)} bytes ({len(data) / 1e6:.1f} MB), CRC-32 {zlib.crc32(data):08x}")
    for per_deg in LEVELS:
        size = sum(len(t) for t in tiles[per_deg].values())
        print(f"  {3600 // per_deg:3d} arc-seconds a cell: {len(tiles[per_deg]):6d} tiles, {size / 1e6:6.2f} MB")


if __name__ == "__main__":
    main()
