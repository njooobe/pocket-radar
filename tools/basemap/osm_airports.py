"""The airports' ground from OpenStreetMap: runways, taxiways, aprons, terminals.

Used by build_basemap.py. The data are asked of QLever's copy of OpenStreetMap
(https://qlever.dev/osm-planet), the whole world in one request of about 40 MB,
and kept in tools/basemap/cache/osm-airports.tsv.gz: a second run asks for
nothing. To have fresh data, delete that file.

OpenStreetMap's data are (c) OpenStreetMap contributors, under the Open
Database License (https://www.openstreetmap.org/copyright): a map made with
them must say so, and its data are offered under the same license.
"""
from __future__ import annotations

import csv
import gzip
import math
import sys
import urllib.parse
import urllib.request
from pathlib import Path

import numpy as np
import shapely

CACHE = Path(__file__).resolve().parent / "cache" / "osm-airports.tsv.gz"
SERVER = "https://qlever.dev/api/osm-planet"
# Every element tagged as one of the four, with its shape already put together
# (a way's line, an area's outline), and the tags that say how wide a runway
# is and whether the thing is still there.
QUERY = """PREFIX osmkey: <https://www.openstreetmap.org/wiki/Key:>
PREFIX geo: <http://www.opengis.net/ont/geosparql#>
SELECT ?element ?kind ?width ?surface ?disused ?abandoned ?geometry WHERE {
  VALUES ?kind { "runway" "taxiway" "apron" "terminal" }
  ?element osmkey:aeroway ?kind .
  ?element geo:hasGeometry/geo:asWKT ?geometry .
  OPTIONAL { ?element osmkey:width ?width }
  OPTIONAL { ?element osmkey:surface ?surface }
  OPTIONAL { ?element osmkey:disused ?disused }
  OPTIONAL { ?element osmkey:abandoned ?abandoned }
}"""


def log(msg: str) -> None:
    print(msg, file=sys.stderr, flush=True)


def fetch() -> Path:
    if not CACHE.exists():
        log("downloading the airports' ground from OpenStreetMap (QLever) ...")
        CACHE.parent.mkdir(parents=True, exist_ok=True)
        req = urllib.request.Request(SERVER, data=urllib.parse.urlencode({"query": QUERY}).encode(),
                                     headers={"User-Agent": "basemap-builder", "Accept": "text/tab-separated-values",
                                              "Accept-Encoding": "gzip"})
        part = CACHE.with_suffix(".part")
        with urllib.request.urlopen(req, timeout=900) as r, open(part, "wb") as f:
            packed = r.headers.get("Content-Encoding") == "gzip"
            out = f if packed else gzip.open(f, "wb")
            while chunk := r.read(1 << 16):
                out.write(chunk)
            if not packed:
                out.close()
        # A query that ran out of time leaves a short answer: the last element is then cut.
        with gzip.open(part, "rt", encoding="utf-8") as f:
            first = f.readline()
        if not first.startswith("?element"):
            raise SystemExit(f"OpenStreetMap's data did not come: {first[:200]!r} (kept in {part})")
        part.rename(CACHE)
    return CACHE


def text(field: str) -> str:
    """A value of the answer without its quotes (and the type some carry after them)."""
    if field.startswith('"'):
        return field[1:field.rindex('"')]
    return field


def width_m(tag: str) -> float:
    """The width a runway's tag gives, in metres; 0 when it says none one can read."""
    tag = tag.strip().lower().replace(",", ".")
    for unit, factor in (("ft", 0.3048), ("feet", 0.3048), ("'", 0.3048), ("m", 1.0), ("", 1.0)):
        if tag.endswith(unit):
            try:
                value = float(tag[:len(tag) - len(unit)]) * factor
            except ValueError:
                continue
            return value if 3 <= value <= 150 else 0
    return 0


def metres(a, b) -> float:
    mid = math.radians((a[1] + b[1]) / 2)
    return math.hypot((b[0] - a[0]) * math.cos(mid), b[1] - a[1]) * 111_195


def bearing(a, b) -> float:
    """Of the line through a and b, 0-180 degrees: a runway has no direction."""
    mid = math.radians((a[1] + b[1]) / 2)
    return math.degrees(math.atan2((b[0] - a[0]) * math.cos(mid), b[1] - a[1])) % 180


def join_runways(pieces: list[list]) -> list[tuple[tuple[float, float], tuple[float, float], float]]:
    """Each runway as its two ends and its width (0 unknown). Pieces drawn one
    after the other in line (a runway mapped in two parts, a displaced
    threshold) are joined, so that a long runway counts as long."""
    changed = True
    while changed:
        changed = False
        at: dict[tuple[float, float], list[int]] = {}
        for i, (a, b, _) in enumerate(pieces):
            at.setdefault(a, []).append(i)
            at.setdefault(b, []).append(i)
        gone = set()
        for point, here in at.items():
            # Two of those that meet here and go the same way (a third may cross them).
            pair = None
            for x in range(len(here)):
                for y in range(x + 1, len(here)):
                    i, j = here[x], here[y]
                    turn = abs(bearing(pieces[i][0], pieces[i][1]) - bearing(pieces[j][0], pieces[j][1]))
                    if pair is None and i != j and not gone & {i, j} and min(turn, 180 - turn) <= 3:
                        pair = (i, j)
            if pair is None:
                continue
            i, j = pair
            far_i = pieces[i][1] if pieces[i][0] == point else pieces[i][0]
            far_j = pieces[j][1] if pieces[j][0] == point else pieces[j][0]
            pieces[i] = [far_i, far_j, max(pieces[i][2], pieces[j][2])]
            gone.add(j)
            changed = True
        pieces = [p for i, p in enumerate(pieces) if i not in gone]
    return [(a, b, w) for a, b, w in pieces if 100 <= metres(a, b) <= 6500]


def load() -> dict:
    """{"runways": [(end, end, width in metres or 0)], "taxiways": [lines],
    "aprons": [areas], "terminals": [areas]}, coordinates as (lon, lat)."""
    kinds, widths, shapes = [], [], []
    csv.field_size_limit(1 << 30)
    with gzip.open(fetch(), "rt", encoding="utf-8", newline="") as f:
        rows = csv.reader(f, delimiter="\t", quoting=csv.QUOTE_NONE)
        next(rows)
        for row in rows:
            if len(row) != 7:
                continue
            _, kind, width, surface, disused, abandoned, geometry = map(text, row)
            if "yes" in (disused, abandoned) or surface == "water":
                continue  # not there any more, or for seaplanes
            kinds.append(kind)
            widths.append(width_m(width))
            shapes.append(geometry)
    geoms = shapely.from_wkt(np.array(shapes, dtype=object), on_invalid="ignore")
    types = shapely.get_type_id(geoms)
    out = {"taxiways": [], "aprons": [], "terminals": []}
    pieces = []
    for kind, width, geom, tid in zip(kinds, widths, geoms, types):
        if geom is None:
            continue
        if kind in ("runway", "taxiway"):
            if tid != 1:
                continue  # drawn as an area as well: the line is there too
            if kind == "taxiway":
                out["taxiways"].append(geom)
                continue
            line = shapely.get_coordinates(geom)
            a, b = tuple(line[0]), tuple(line[-1])
            along = sum(metres(p, q) for p, q in zip(line, line[1:]))
            if a != b and along <= metres(a, b) * 1.02:  # straight: a runway as the map draws one
                pieces.append([a, b, width])
        elif tid in (3, 6):  # an area, in one part or more
            out["aprons" if kind == "apron" else "terminals"].append(geom)
    out["runways"] = join_runways(pieces)
    return out
