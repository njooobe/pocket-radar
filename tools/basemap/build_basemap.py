#!/usr/bin/env python3
# /// script
# requires-python = ">=3.10"
# dependencies = ["shapely>=2.0", "numpy"]
# ///
"""Builds the device's vector map (.prmap).

Usage:  uv run tools/basemap/build_basemap.py [--out out/basemap.prmap]
        uv run tools/basemap/build_basemap.py --card [--out out/basemap-card.prmap]

With no options it makes the map that lives in the flash (under 8 MB). With
--card it makes the one for the SD card (to copy to pocket-radar/basemap.prmap):
the same, plus a third level of detail with roads, railways, towns, the
smaller airfields and the airports' taxiways, aprons and terminals.

Source data, downloaded on the first run into tools/basemap/cache/:
  - Natural Earth (public domain): land, lakes, rivers, borders, urban areas,
    cities; for the card also roads and railways
  - OurAirports (public domain): airports, and the runways OpenStreetMap lacks
  - OpenStreetMap (ODbL, https://www.openstreetmap.org/copyright): runways; for
    the card also taxiways, aprons and terminals (osm_airports.py asks QLever's
    copy of it for them, once)
  - GeoNames (CC BY 4.0, https://www.geonames.org), for the card only: the
    places with 500 inhabitants or more (cities500)

The file format is described in tools/basemap/FORMAT.md.
"""
from __future__ import annotations

import argparse
import csv
import io
import json
import math
import struct
import sys
import time
import unicodedata
import urllib.request
import zipfile
from pathlib import Path

import numpy as np
import shapely
from shapely.geometry import shape

import osm_airports

HERE = Path(__file__).resolve().parent
CACHE = HERE / "cache"
NE_URL = "https://raw.githubusercontent.com/nvkelso/natural-earth-vector/master/geojson/"
AIRPORTS_URL = "https://davidmegginson.github.io/ourairports-data/airports.csv"
RUNWAYS_URL = "https://davidmegginson.github.io/ourairports-data/runways.csv"
GEONAMES_URL = "https://download.geonames.org/export/dump/cities500.zip"

# Kinds of element in a tile.
LAND, URBAN, LAKE, RIVER, BORDER = 1, 2, 3, 4, 5
ROAD, RAIL, PLACE, AIRFIELD = 6, 7, 8, 9   # only in the map for the card
RUNWAY = 10
TAXIWAY, APRON, TERMINAL = 11, 12, 13      # the rest of an airport's ground: only in the map for the card
LINES = (RIVER, BORDER, ROAD, RAIL, RUNWAY, TAXIWAY)
# The order the device draws them in: the order they have in the tile.
DRAW_ORDER = {LAND: 0, URBAN: 1, LAKE: 2, RIVER: 3, BORDER: 4, RAIL: 5, ROAD: 6, APRON: 7, TERMINAL: 8, TAXIWAY: 9,
              RUNWAY: 10, AIRFIELD: 11, PLACE: 12}
# A runway's importance says its size, its width, and which of its two points
# are ends of the runway itself: a tile's edge cuts the few that cross it.
RUNWAY_LONG_M, RUNWAY_MEDIUM_M = 2400, 1200   # sizes 0, 1 and (shorter) 2
RUNWAY_WIDTH_STEP_M, RUNWAY_WIDTH_SHIFT = 5, 2  # four bits: 5 to 75 m, 0 when not known
RUNWAY_FIRST_IS_END, RUNWAY_LAST_IS_END = 0x40, 0x80
# OpenStreetMap draws an airport's ground to the metre; the closest view has 39 m
# to a pixel. Points nearer than this to the line through their neighbours go.
GROUND_TOLERANCE = 0.00005  # degrees: about 5 m
# An OurAirports runway this near to one of OpenStreetMap's is the same runway.
SAME_RUNWAY_DEG = 0.004

# Levels of detail, from the widest to the finest. The device uses the first
# whose min_mpp (metres per pixel) is not above the scale of the view.
LODS = [
    dict(
        tile_deg=10.0, min_mpp=2000, simplify=0.004, min_area=2e-5,
        land=["ne_50m_land"], lakes="ne_50m_lakes", rivers="ne_50m_rivers_lake_centerlines",
        borders="ne_50m_admin_0_boundary_lines_land", urban=None, max_river_rank=6,
    ),
    dict(
        tile_deg=2.0, min_mpp=0, simplify=0.0004, min_area=4e-7,
        land=["ne_10m_land", "ne_10m_minor_islands"], lakes="ne_10m_lakes",
        rivers="ne_10m_rivers_lake_centerlines", borders="ne_10m_admin_0_boundary_lines_land",
        urban="ne_10m_urban_areas", max_river_rank=99,
    ),
]

# The map for the card: the first two levels are the same (the second stops
# sooner), the third has tiles of 1° and brings roads, railways and names.
CARD_LODS = [
    LODS[0],
    dict(LODS[1], min_mpp=800),
    dict(
        tile_deg=1.0, min_mpp=0, simplify=0.0002, min_area=1e-7,
        land=["ne_10m_land", "ne_10m_minor_islands"], lakes="ne_10m_lakes",
        rivers="ne_10m_rivers_lake_centerlines", borders="ne_10m_admin_0_boundary_lines_land",
        urban="ne_10m_urban_areas", max_river_rank=99,
        roads="ne_10m_roads", rails="ne_10m_railroads", names=True,
    ),
]
LOD_HAS_NAMES = 1          # bit of the "options" field of a level
MAX_TOWNS_PER_TILE = 800   # the most important: a view shows a handful

FORMAT_VERSION = 2
PLACE_SIZE, AIRPORT_SIZE = 56, 16
NAME_BYTES = 22   # one name, in UTF-8; a place carries two (English, Italian)
KEPT_ACCENTS = "ÀÈÉÌÒÙ"  # the only accents the device's font draws


def log(msg: str) -> None:
    print(msg, file=sys.stderr, flush=True)


def fetch(url: str, name: str) -> Path:
    CACHE.mkdir(parents=True, exist_ok=True)
    path = CACHE / name
    if not path.exists():
        log(f"downloading {name} ...")
        req = urllib.request.Request(url, headers={"User-Agent": "pocket-radar-basemap"})
        with urllib.request.urlopen(req, timeout=120) as r, open(path, "wb") as f:
            while chunk := r.read(1 << 16):
                f.write(chunk)
    return path


def load(name: str):
    """Returns (geometries, properties) of a Natural Earth file."""
    data = json.loads(fetch(NE_URL + name + ".geojson", name + ".geojson").read_text(encoding="utf-8"))
    geoms, props = [], []
    for feat in data["features"]:
        if feat.get("geometry") is None:
            continue
        geoms.append(shape(feat["geometry"]))
        props.append({k.lower(): v for k, v in (feat.get("properties") or {}).items()})
    return np.array(geoms, dtype=object), props


# ------------------------------------------------------------------ tiling ---


class Tiler:
    """Cuts geometries along the grid of a level of detail."""

    def __init__(self, tile_deg: float):
        self.tile = tile_deg
        self.cols = round(360 / tile_deg)
        self.rows = round(180 / tile_deg)
        self.features: dict[tuple[int, int], list[tuple[int, int, np.ndarray]]] = {}
        self.points: dict[tuple[int, int], list[tuple[int, int, int, int, bytes]]] = {}
        self.base_land: set[tuple[int, int]] = set()
        self.has_names = False

    def lon(self, tx: int) -> float:
        return -180.0 + tx * self.tile

    def lat(self, ty: int) -> float:  # north edge of row ty
        return 90.0 - ty * self.tile

    def add_layer(self, geoms, kind: int, ranks=None, polygons=True, detect_full=False):
        if len(geoms) == 0:
            return
        ranks = np.zeros(len(geoms), dtype=int) if ranks is None else np.asarray(ranks, dtype=int)
        self._split(geoms, ranks, 0, 0, self.cols, self.rows, kind, polygons, detect_full)

    def _split(self, geoms, ranks, tx0, ty0, tx1, ty1, kind, polygons, detect_full):
        if len(geoms) == 0:
            return
        if detect_full:
            box_area = (tx1 - tx0) * (ty1 - ty0) * self.tile * self.tile
            if shapely.area(geoms).sum() >= box_area * (1 - 1e-9):
                for ty in range(ty0, ty1):
                    for tx in range(tx0, tx1):
                        self.base_land.add((tx, ty))
                return
        nx, ny = tx1 - tx0, ty1 - ty0
        if nx == 1 and ny == 1:
            self._emit(geoms, ranks, tx0, ty0, kind, polygons)
            return
        if nx >= ny:
            mid = tx0 + nx // 2
            halves = [(tx0, ty0, mid, ty1), (mid, ty0, tx1, ty1)]
        else:
            mid = ty0 + ny // 2
            halves = [(tx0, ty0, tx1, mid), (tx0, mid, tx1, ty1)]
        bounds = shapely.bounds(geoms)
        for a, b, c, d in halves:
            x0, x1 = self.lon(a), self.lon(c)
            y1, y0 = self.lat(b), self.lat(d)  # b is the northern row
            mask = (bounds[:, 0] < x1) & (bounds[:, 2] > x0) & (bounds[:, 1] < y1) & (bounds[:, 3] > y0)
            if not mask.any():
                continue
            sub = shapely.clip_by_rect(geoms[mask], x0, y0, x1, y1)
            keep = ~shapely.is_empty(sub)
            self._split(sub[keep], ranks[mask][keep], a, b, c, d, kind, polygons, detect_full)

    def _quantize(self, coords: np.ndarray, tx: int, ty: int) -> np.ndarray:
        u = np.rint((coords[:, 0] - self.lon(tx)) / self.tile * 65535)
        v = np.rint((self.lat(ty) - coords[:, 1]) / self.tile * 65535)
        q = np.stack([np.clip(u, 0, 65535), np.clip(v, 0, 65535)], axis=1).astype(np.int64)
        keep = np.ones(len(q), dtype=bool)
        keep[1:] = np.any(q[1:] != q[:-1], axis=1)  # no identical consecutive points
        return q[keep]

    def _emit(self, geoms, ranks, tx, ty, kind, polygons):
        out = self.features.setdefault((tx, ty), [])
        for geom, rank in zip(geoms, ranks):
            for part in shapely.get_parts(geom):
                tid = shapely.get_type_id(part)
                if polygons and tid == 3:  # Polygon
                    rings = [part.exterior, *part.interiors]
                    for ring in rings:
                        q = self._quantize(np.asarray(ring.coords)[:-1, :2], tx, ty)
                        if len(q) > 1 and np.array_equal(q[0], q[-1]):
                            q = q[:-1]
                        if len(q) >= 3:
                            out.append((kind, int(rank), q))
                elif not polygons and tid == 1:  # LineString
                    q = self._quantize(np.asarray(part.coords)[:, :2], tx, ty)
                    if len(q) >= 2:
                        out.append((kind, int(rank), q))
                elif tid == 7:  # GeometryCollection left by the cutting
                    self._emit(np.array([part], dtype=object), [rank], tx, ty, kind, polygons)

    def add_runway(self, size: int, a: tuple[float, float], b: tuple[float, float], width_m: float = 0):
        """A runway from `a` to `b` (lon, lat), in every tile it touches."""
        steps = min(15, max(1, round(width_m / RUNWAY_WIDTH_STEP_M))) if width_m else 0
        size |= steps << RUNWAY_WIDTH_SHIFT
        line = shapely.LineString([a, b])
        tx0, tx1 = sorted(int((p[0] + 180.0) // self.tile) for p in (a, b))
        ty0, ty1 = sorted(int((90.0 - p[1]) // self.tile) for p in (a, b))
        for ty in range(max(0, ty0), min(self.rows - 1, ty1) + 1):
            for tx in range(max(0, tx0), min(self.cols - 1, tx1) + 1):
                part = shapely.clip_by_rect(line, self.lon(tx), self.lat(ty + 1), self.lon(tx + 1), self.lat(ty))
                if shapely.get_type_id(part) != 1 or part.is_empty:
                    continue
                ends = np.asarray(part.coords)[[0, -1], :2]
                q = self._quantize(ends, tx, ty)
                if len(q) < 2:
                    continue
                first, last = (any(np.allclose(e, p, rtol=0, atol=1e-9) for p in (a, b)) for e in ends)
                flags = (RUNWAY_FIRST_IS_END if first else 0) | (RUNWAY_LAST_IS_END if last else 0)
                self.features.setdefault((tx, ty), []).append((RUNWAY, size | flags, q))

    def add_point(self, kind: int, rank: int, lat: float, lon: float, text: bytes):
        """A point with a name (a town, an airfield) in the tile that holds it."""
        tx = min(self.cols - 1, max(0, int((lon + 180.0) // self.tile)))
        ty = min(self.rows - 1, max(0, int((90.0 - lat) // self.tile)))
        u = int(min(65535, max(0, round((lon - self.lon(tx)) / self.tile * 65535))))
        v = int(min(65535, max(0, round((self.lat(ty) - lat) / self.tile * 65535))))
        self.points.setdefault((tx, ty), []).append((kind, int(rank), u, v, text))
        self.has_names = True

    def tile_bytes(self, tx: int, ty: int) -> bytes:
        # In drawing order; among the roads the minor ones first, so that the
        # motorways pass over them. (The sort is stable: ties keep the order in
        # which they came, and the map for the flash comes out as before.)
        feats = sorted(self.features.get((tx, ty), []),
                       key=lambda f: (DRAW_ORDER[f[0]], -f[1] if f[0] == ROAD else 0))
        chunks = []
        for kind, rank, q in feats:
            # a ring or a line cannot have more than 65535 points: it is split
            step = 65535
            for i in range(0, len(q), step - 1 if kind in LINES else step):
                part = q[i:i + step]
                if len(part) < (2 if kind in LINES else 3):
                    continue
                chunks.append(struct.pack("<BBH", kind, min(rank, 255), len(part)))
                chunks.append(part.astype("<u2").tobytes())
        # The names: the first "point" is the position, the next ones are the
        # text in groups of four bytes. Most important first, airfields first.
        pts = sorted(self.points.get((tx, ty), []), key=lambda f: (DRAW_ORDER[f[0]], f[1]))
        towns = 0
        for kind, rank, u, v, text in pts:
            if kind == PLACE:
                towns += 1
                if towns > MAX_TOWNS_PER_TILE:
                    continue
            padded = text + b"\0" * (-len(text) % 4)
            chunks.append(struct.pack("<BBHHH", kind, min(rank, 255), 1 + len(padded) // 4, u, v))
            chunks.append(padded)
        return b"".join(chunks)


# Natural Earth's roads are traced roughly: more precision than this (about
# 50 m) would be fake.
ROAD_TOLERANCE = 0.0005


def road_rank(p: dict) -> int:
    """0 motorways and expressways, 1 main roads, 2 the others; -1 = dropped."""
    kind = str(p.get("type") or "")
    scale = int(p.get("scalerank") or 9)
    if kind.startswith("Ferry"):
        return -1
    if kind in ("Major Highway", "Beltway", "Bypass"):
        return 0 if int(p.get("expressway") or 0) or scale <= 4 else 1
    if kind == "Secondary Highway":
        return 1
    if kind == "Unknown":  # most of Asia: the scale decides
        return 0 if scale <= 4 else 1 if scale <= 7 else 2
    return 2


def build_lod(cfg: dict) -> Tiler:
    t0 = time.time()
    tiler = Tiler(cfg["tile_deg"])
    tol, min_area = cfg["simplify"], cfg["min_area"]

    def polys(names):
        geoms = np.concatenate([load(n)[0] for n in names])
        geoms = shapely.make_valid(geoms)
        geoms = shapely.simplify(geoms, tol, preserve_topology=True)
        return geoms[shapely.area(geoms) >= min_area]

    tiler.add_layer(polys(cfg["land"]), LAND, detect_full=True)
    if cfg["urban"]:
        tiler.add_layer(polys([cfg["urban"]]), URBAN)
    tiler.add_layer(polys([cfg["lakes"]]), LAKE)

    geoms, props = load(cfg["rivers"])
    ranks = np.array([int(p.get("scalerank") or 0) for p in props])
    keep = ranks <= cfg["max_river_rank"]
    tiler.add_layer(shapely.simplify(geoms[keep], tol), RIVER, ranks[keep], polygons=False)

    geoms, _ = load(cfg["borders"])
    tiler.add_layer(shapely.simplify(geoms, tol), BORDER, polygons=False)

    if cfg.get("rails"):
        geoms, props = load(cfg["rails"])
        # category 1 and 2 are the lines in service; the rest (being built,
        # closed, train ferries) does not help to find one's way.
        keep = np.array([int(p.get("category") or 0) in (1, 2) for p in props])
        tiler.add_layer(shapely.simplify(geoms[keep], ROAD_TOLERANCE), RAIL, polygons=False)
    if cfg.get("roads"):
        geoms, props = load(cfg["roads"])
        ranks = np.array([road_rank(p) for p in props])
        keep = ranks >= 0
        tiler.add_layer(shapely.simplify(geoms[keep], ROAD_TOLERANCE), ROAD, ranks[keep], polygons=False)

    n = sum(len(v) for v in tiler.features.values())
    log(f"level {cfg['tile_deg']:g}°: {len(tiler.features)} tiles with geometry, "
        f"{len(tiler.base_land)} all land, {n} elements ({time.time() - t0:.0f} s)")
    return tiler


# ---------------------------------------------------------- places, airports ---


# Typographic apostrophes and dashes, written as the plain ones the font has
# (Natural Earth spells L’Aquila with a curly one).
PLAIN_MARKS = str.maketrans({"’": "'", "‘": "'", "ʼ": "'", "ʻ": "'", "`": "'", "´": "'",
                             "–": "-", "—": "-", "‐": "-", "‑": "-"})


def device_text(s: str, max_bytes: int) -> bytes:
    """Capitals, without the marks the font lacks, at most max_bytes in UTF-8."""
    out = []
    for ch in s.upper().translate(PLAIN_MARKS):
        if ch in KEPT_ACCENTS or (ch.isascii() and (ch.isalnum() or ch in " .'-")):
            out.append(ch)
            continue
        base = unicodedata.normalize("NFKD", ch).encode("ascii", "ignore").decode()
        out.append(base if base else ("SS" if ch == "ẞ" else ""))
    text = " ".join("".join(out).split())
    data = b""
    for ch in text:
        enc = ch.encode("utf-8")
        if len(data) + len(enc) > max_bytes:
            break
        data += enc
    return data


def ne_names(p: dict) -> tuple[str, str]:
    """A Natural Earth place's English name, and its Italian one (the English one when it has none)."""
    english = str(p.get("name_en") or p.get("name") or p.get("nameascii") or "")
    return english, str(p.get("name_it") or english)


def plain(name: bytes) -> bytes:
    return unicodedata.normalize("NFKD", name.decode("utf-8")).encode("ascii", "ignore")


def names_text(english: bytes, italian: bytes) -> bytes:
    """A place's text (FORMAT.md): the English name, then a zero and the Italian
    one when it is another name. Names that differ only in their accents
    (ARRÉRIDJ, ARRERIDJ) are the same name: the English one is enough."""
    if not italian or plain(italian) == plain(english):
        return english
    return english + b"\0" + italian


def build_places() -> bytes:
    _, props = load("ne_10m_populated_places")
    rows = []
    for p in props:
        english, italian = ne_names(p)
        lat, lon = p.get("latitude"), p.get("longitude")
        if lat is None or lon is None:
            continue
        en = device_text(english, NAME_BYTES)
        if not en:
            continue
        text = names_text(en, device_text(italian, NAME_BYTES))
        rank = max(0, min(10, int(p.get("scalerank") or 0)))
        rows.append((rank, -float(p.get("pop_max") or 0), float(lat), float(lon), text))
    rows.sort()
    out = bytearray()
    for rank, _, lat, lon, text in rows:
        # 46 bytes of text: two names and a zero after each.
        out += struct.pack("<iiBB46s", round(lat * 1e5), round(lon * 1e5), rank, 0, text)
    assert len(out) == len(rows) * PLACE_SIZE
    two = sum(1 for r in rows if b"\0" in r[4])
    log(f"cities: {len(rows)} ({two} with an Italian name of their own)")
    return bytes(out)


def build_airports() -> bytes:
    """Airports with an IATA code. The rank decides from which zoom they show:
    2 = large and notable, 3 = large, or medium and notable, 4 = medium with
    scheduled flights, 6 = medium without them, 8 = small with scheduled flights."""
    # Natural Earth lists about 900 notable airports: it helps to sort by importance.
    _, ne_props = load("ne_10m_airports")
    notable = {str(p.get("iata_code") or "").upper(): int(p.get("scalerank") or 9) for p in ne_props}
    path = fetch(AIRPORTS_URL, "airports.csv")
    rows = []
    with open(path, newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            iata = (r.get("iata_code") or "").strip().upper()
            if len(iata) != 3 or not iata.isalnum():
                continue
            kind, scheduled = r.get("type"), (r.get("scheduled_service") or "") == "yes"
            known = iata in notable
            if kind == "large_airport":
                rank = 2 if known else 3
            elif kind == "medium_airport":
                rank = 3 if (known and scheduled) else 4 if scheduled else 6
            elif kind == "small_airport" and scheduled:
                rank = 8
            else:
                continue
            try:
                lat, lon = float(r["latitude_deg"]), float(r["longitude_deg"])
            except (KeyError, ValueError):
                continue
            icao = (r.get("icao_code") or r.get("gps_code") or "").strip().upper()[:4]
            rows.append((rank, notable.get(iata, 99), iata, lat, lon, icao))
    rows.sort()
    out = bytearray()
    for rank, _, iata, lat, lon, icao in rows:
        out += struct.pack("<iiB3s4s", round(lat * 1e5), round(lon * 1e5), rank,
                           iata.encode("ascii"), icao.encode("ascii", "ignore"))
    assert len(out) == len(rows) * AIRPORT_SIZE
    log(f"airports: {len(rows)}")
    return bytes(out)


def runway_size(length: float) -> int:
    return 0 if length >= RUNWAY_LONG_M else 1 if length >= RUNWAY_MEDIUM_M else 2


def add_runways(tiler: Tiler, osm: list) -> None:
    """Each runway as a line from one end to the other: OpenStreetMap's, and
    those of OurAirports' list (the ones whose two ends it knows) that
    OpenStreetMap does not have."""
    for a, b, width in osm:
        tiler.add_runway(runway_size(osm_airports.metres(a, b)), a, b, width)
    known = shapely.STRtree([shapely.LineString([a, b]) for a, b, _ in osm])
    with open(fetch(AIRPORTS_URL, "airports.csv"), newline="", encoding="utf-8") as f:
        kinds = {r["ident"]: r.get("type") for r in csv.DictReader(f)}
    count = 0
    with open(fetch(RUNWAYS_URL, "runways.csv"), newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            if (r.get("closed") or "0") == "1" or "WATER" in (r.get("surface") or "").upper():
                continue
            if kinds.get(r.get("airport_ident")) not in ("large_airport", "medium_airport", "small_airport"):
                continue  # closed, or for seaplanes, helicopters, balloons
            try:
                a = (float(r["le_longitude_deg"]), float(r["le_latitude_deg"]))
                b = (float(r["he_longitude_deg"]), float(r["he_latitude_deg"]))
            except (KeyError, ValueError):
                continue  # most small airfields: the list has no ends for them
            mid = math.radians((a[1] + b[1]) / 2)
            length = math.hypot((b[0] - a[0]) * math.cos(mid), b[1] - a[1]) * 111_195
            # A wrong end makes a line across the map: the length the list
            # gives says which ones to leave out.
            declared = float(r.get("length_ft") or 0) * 0.3048
            if not 100 <= length <= 6500 or (declared and not declared / 2 <= length <= declared * 2):
                continue
            middle = shapely.Point((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)
            if len(known.query(middle, predicate="dwithin", distance=SAME_RUNWAY_DEG)):
                continue
            try:
                width = float(r.get("width_ft") or 0) * 0.3048
            except ValueError:
                width = 0
            tiler.add_runway(runway_size(length), a, b, width if 3 <= width <= 150 else 0)
            count += 1
    log(f"runways: {len(osm)} from OpenStreetMap, {count} more from OurAirports")


def add_ground(tiler: Tiler, osm: dict) -> None:
    """Taxiways as lines, aprons and terminals as areas, from OpenStreetMap."""
    def simple(geoms):
        return shapely.make_valid(shapely.simplify(np.array(geoms, dtype=object), GROUND_TOLERANCE))
    tiler.add_layer(simple(osm["taxiways"]), TAXIWAY, polygons=False)
    tiler.add_layer(simple(osm["aprons"]), APRON)
    tiler.add_layer(simple(osm["terminals"]), TERMINAL)
    log(f"airports' ground: {len(osm['taxiways'])} taxiways, {len(osm['aprons'])} aprons, "
        f"{len(osm['terminals'])} terminals")


# The screen is 128 pixels wide: a name over 18 characters finds no room.
TOWN_NAME_CHARS = 18
SAINTS = [("SANT'", "S."), ("SANTA ", "S. "), ("SANTO ", "S. "), ("SAN ", "S. "), ("SAO ", "S. "),
          ("SAINTE-", "STE-"), ("SAINT-", "ST-"), ("SAINTE ", "STE. "), ("SAINT ", "ST. "), ("SANKT ", "ST. ")]
# Words that cannot end a shortened name ("CASTELNUOVO DI").
CONNECTORS = {"DEL", "DELLA", "DELLO", "DEI", "DEGLI", "DELLE", "DI", "DE", "DA", "SUL", "SULLA", "SULLO",
              "IN", "A", "AL", "ALLA", "NEL", "CON", "E", "ED", "LA", "LE", "LES", "DU", "DES", "SUR", "EN",
              "AN", "AM", "DER", "IM", "BEI", "ZU", "UND", "OF", "ON", "UPON", "THE", "AND", "Y", "VON", "VAN",
              "OB", "NAD", "POD", "NA", "DO", "DOS", "DAS", "VOR", "AUF", "UNTER", "AUX", "SOUS", "LOS",
              "LAS", "EL", "BY", "NEXT", "ST.", "S."}


def short_town_name(name: str) -> str:
    """Shortens as road signs do: S. BENEDETTO DEL TRONTO becomes S. BENEDETTO."""
    if len(name) <= TOWN_NAME_CHARS:
        return name
    for long, short in SAINTS:
        if name.startswith(long):
            name = short + name[len(long):]
        name = name.replace(" " + long, " " + short)
    words = name.split(" ")
    cut = False
    while len(words) > 1 and len(" ".join(words)) > TOWN_NAME_CHARS:
        words.pop()
        cut = True
    while len(words) > 1 and (words[-1] in CONNECTORS or words[-1].endswith("'")):
        words.pop()
    name = " ".join(words)
    # A double name cut in the middle (ACILIA-CASTEL FUSANO-OSTIA ANTICA) stops
    # at the first of the two; one too long without spaces, at the dash.
    if cut and "-" in words[-1]:
        name = name[:name.rindex("-")]
    if len(name) > TOWN_NAME_CHARS and "-" in name[:TOWN_NAME_CHARS + 1]:
        name = name[:name.rindex("-", 0, TOWN_NAME_CHARS + 1)]
    return name


def town_text(name: str) -> bytes:
    return device_text(short_town_name(device_text(name, 80).decode("utf-8")), NAME_BYTES)


def town_importance(population: float) -> int:
    """From 0 (the largest cities) to 255 (no known inhabitants), on a log
    scale: it puts the towns of different tiles in one order."""
    return int(min(255, max(0, round(255 - 14.2 * math.log(max(population, 0) + 1)))))


def add_towns(tiler: Tiler) -> None:
    """GeoNames' towns. The cities Natural Earth knows take its names, the
    English one and the Italian one (Munich, Monaco di Baviera)."""
    with zipfile.ZipFile(fetch(GEONAMES_URL, "cities500.zip")) as z:
        lines = io.TextIOWrapper(z.open("cities500.txt"), encoding="utf-8").read().splitlines()
    towns = []   # [lat, lon, inhabitants, text (names_text)]
    cells: dict[tuple[int, int], list[int]] = {}
    names = []   # for each town, the set of its names (to recognise Natural Earth's cities)
    for line in lines:
        f = line.split("\t")
        if len(f) < 15 or f[7] in ("PPLX", "PPLH", "PPLQ", "PPLW", "PPLCH"):
            continue  # districts, places abandoned or gone
        lat, lon, pop = float(f[4]), float(f[5]), float(f[14] or 0)
        text = town_text(f[1]) or town_text(f[2])
        if not text:
            continue
        cells.setdefault((int(lat // 0.25), int(lon // 0.25)), []).append(len(towns))
        towns.append([lat, lon, pop, text])
        names.append({f[1].casefold(), f[2].casefold(), *(a.casefold() for a in f[3].split(","))})

    _, props = load("ne_10m_populated_places")
    renamed = added = 0
    for p in props:
        lat, lon = p.get("latitude"), p.get("longitude")
        english, italian = ne_names(p)
        en = town_text(english)
        if lat is None or lon is None or not en:
            continue
        text = names_text(en, town_text(italian))
        lat, lon, pop = float(lat), float(lon), float(p.get("pop_max") or 0)
        known = {str(p.get(k) or "").casefold() for k in ("name", "nameascii", "name_en", "name_it", "namealt")} - {""}
        best = -1
        cy, cx = int(lat // 0.25), int(lon // 0.25)
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                for i in cells.get((cy + dy, cx + dx), []):
                    t = towns[i]
                    if abs(t[0] - lat) > 0.2 or abs(t[1] - lon) > 0.25:
                        continue
                    if names[i] & known and (best < 0 or t[2] > towns[best][2]):
                        best = i
        if best >= 0:  # the same city: it takes Natural Earth's names and the population of the urban area
            towns[best][3] = text
            towns[best][2] = max(towns[best][2], pop)
            renamed += 1
        else:
            towns.append([lat, lon, pop, text])
            added += 1
    for lat, lon, pop, text in sorted(towns, key=lambda t: -t[2]):
        tiler.add_point(PLACE, town_importance(pop), lat, lon, text)
    two = sum(1 for t in towns if b"\0" in t[3])
    log(f"towns: {len(towns)} ({renamed} with Natural Earth's names, {added} only there, "
        f"{two} with an Italian name of their own)")


def add_airfields(tiler: Tiler) -> None:
    """The fields the general list leaves out: medium airports without an IATA
    code (rank 6), small ones with an IATA code but no scheduled flights (9),
    small ones with only an ICAO code (10). Those without a real code stay out."""
    n = 0
    with open(fetch(AIRPORTS_URL, "airports.csv"), newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            kind, scheduled = r.get("type"), (r.get("scheduled_service") or "") == "yes"
            iata = (r.get("iata_code") or "").strip().upper()
            iata = iata if len(iata) == 3 and iata.isalnum() else ""
            icao = (r.get("icao_code") or "").strip().upper()
            if kind == "medium_airport" and not iata:
                gps, ident = (r.get("gps_code") or "").strip().upper(), (r.get("ident") or "").strip().upper()
                code = next((c for c in (icao, gps, ident) if len(c) == 4 and c.isalnum()), "")
                rank = 6
            elif kind == "small_airport" and iata and not scheduled:
                code, rank = iata, 9
            elif kind == "small_airport" and not iata:
                code, rank = (icao if len(icao) == 4 and icao.isalnum() else ""), 10
            else:
                continue  # already in the general list, or heliports, seaplane bases, closed
            if not code or not code.isascii():
                continue
            try:
                lat, lon = float(r["latitude_deg"]), float(r["longitude_deg"])
            except (KeyError, ValueError):
                continue
            tiler.add_point(AIRFIELD, rank, lat, lon, code.encode("ascii"))
            n += 1
    log(f"minor airfields: {n}")


# ------------------------------------------------------------------- output ---


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--card", action="store_true",
                    help="the map for the SD card: roads, railways, towns and minor airfields")
    ap.add_argument("--out", default=None)
    args = ap.parse_args()
    lods = CARD_LODS if args.card else LODS
    if args.out is None:
        args.out = str(HERE.parents[1] / "out" / ("basemap-card.prmap" if args.card else "basemap.prmap"))

    tilers = [build_lod(cfg) for cfg in lods]
    osm = osm_airports.load()
    for cfg, t in zip(lods, tilers):
        if cfg["tile_deg"] <= 2:  # where the view is close enough to see one
            add_runways(t, osm["runways"])
        if cfg.get("names"):
            add_ground(t, osm)
            add_towns(t)
            add_airfields(t)
    places, airports = build_places(), build_airports()

    header_size = 32 + 16 * len(lods)
    index_sizes = [t.cols * t.rows * 8 for t in tilers]
    offset = header_size + sum(index_sizes)
    indexes, blobs = [], []
    for t in tilers:
        index = bytearray()
        for ty in range(t.rows):
            for tx in range(t.cols):
                data = t.tile_bytes(tx, ty)
                flags = 0x80000000 if (tx, ty) in t.base_land else 0
                assert len(data) < 0x80000000
                index += struct.pack("<II", offset if data else 0, len(data) | flags)
                if data:
                    blobs.append(data)
                    offset += len(data)
        indexes.append(bytes(index))
    places_offset = offset
    airports_offset = places_offset + len(places)
    file_size = airports_offset + len(airports)

    out = bytearray()
    out += struct.pack("<4sHHIIIIII", b"PRBM", FORMAT_VERSION, len(lods), places_offset, len(places) // PLACE_SIZE,
                       airports_offset, len(airports) // AIRPORT_SIZE, file_size, 0)
    index_offset = header_size
    for cfg, t, size in zip(lods, tilers, index_sizes):
        out += struct.pack("<HHHHII", round(cfg["tile_deg"] * 100), t.cols, t.rows,
                           LOD_HAS_NAMES if t.has_names else 0, cfg["min_mpp"], index_offset)
        index_offset += size
    for index in indexes:
        out += index
    for blob in blobs:
        out += blob
    out += places
    out += airports
    assert len(out) == file_size

    path = Path(args.out)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(out)
    sizes = sorted((len(b) for b in blobs), reverse=True)
    log(f"wrote {path}: {file_size / 1e6:.2f} MB (largest tile {sizes[0] / 1024:.0f} KB, "
        f"the hundredth {sizes[min(99, len(sizes) - 1)] / 1024:.0f} KB)")


if __name__ == "__main__":
    main()
