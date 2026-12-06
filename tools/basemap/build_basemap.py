#!/usr/bin/env python3
# /// script
# requires-python = ">=3.10"
# dependencies = ["shapely>=2.0", "numpy"]
# ///
"""Costruisce la mappa vettoriale del dispositivo (.prmap).

Uso:  uv run tools/basemap/build_basemap.py [--out out/basemap.prmap]
      uv run tools/basemap/build_basemap.py --card [--out out/basemap-card.prmap]

Senza opzioni produce la mappa che sta nella flash (meno di 8 MB). Con --card
produce quella per la scheda SD (da copiare in pocket-radar/basemap.prmap): la
stessa, più un terzo livello di dettaglio con strade, ferrovie, i paesi e i
campi di volo minori.

Dati di partenza, scaricati alla prima esecuzione in tools/basemap/cache/:
  - Natural Earth (pubblico dominio): terre, laghi, fiumi, confini, aree
    urbane, città; per la scheda anche strade e ferrovie
  - OurAirports (pubblico dominio): aeroporti
  - GeoNames (CC BY 4.0, https://www.geonames.org), solo per la scheda: i
    centri abitati da 500 abitanti in su (cities500)

Il formato del file è descritto in tools/basemap/FORMAT.md.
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

HERE = Path(__file__).resolve().parent
CACHE = HERE / "cache"
NE_URL = "https://raw.githubusercontent.com/nvkelso/natural-earth-vector/master/geojson/"
AIRPORTS_URL = "https://davidmegginson.github.io/ourairports-data/airports.csv"
GEONAMES_URL = "https://download.geonames.org/export/dump/cities500.zip"

# Tipi di elemento dentro un tile.
LAND, URBAN, LAKE, RIVER, BORDER = 1, 2, 3, 4, 5
ROAD, RAIL, PLACE, AIRFIELD = 6, 7, 8, 9   # solo nella mappa per la scheda
LINES = (RIVER, BORDER, ROAD, RAIL)
# L'ordine in cui il dispositivo li disegna: è l'ordine in cui stanno nel tile.
DRAW_ORDER = {LAND: 0, URBAN: 1, LAKE: 2, RIVER: 3, BORDER: 4, RAIL: 5, ROAD: 6, AIRFIELD: 7, PLACE: 8}

# Livelli di dettaglio, dal più largo al più fine. Il dispositivo usa il primo
# il cui min_mpp (metri per pixel) non supera la scala della vista.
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

# La mappa per la scheda: i primi due livelli sono gli stessi (il secondo si
# ferma prima), il terzo ha tile di 1° e porta con sé strade, ferrovie e nomi.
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
LOD_HAS_NAMES = 1          # bit del campo "opzioni" di un livello
MAX_TOWNS_PER_TILE = 800   # i più importanti: una vista ne mostra una manciata

PLACE_SIZE, AIRPORT_SIZE = 32, 16
KEPT_ACCENTS = "ÀÈÉÌÒÙ"  # gli unici accenti che il font del dispositivo disegna


def log(msg: str) -> None:
    print(msg, file=sys.stderr, flush=True)


def fetch(url: str, name: str) -> Path:
    CACHE.mkdir(parents=True, exist_ok=True)
    path = CACHE / name
    if not path.exists():
        log(f"scarico {name} ...")
        req = urllib.request.Request(url, headers={"User-Agent": "pocket-radar-basemap"})
        with urllib.request.urlopen(req, timeout=120) as r, open(path, "wb") as f:
            while chunk := r.read(1 << 16):
                f.write(chunk)
    return path


def load(name: str):
    """Restituisce (geometrie, proprietà) di un file Natural Earth."""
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
    """Ritaglia le geometrie sulla griglia di un livello di dettaglio."""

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

    def lat(self, ty: int) -> float:  # bordo nord della riga ty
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
            y1, y0 = self.lat(b), self.lat(d)  # b è la riga più a nord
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
        keep[1:] = np.any(q[1:] != q[:-1], axis=1)  # via i punti consecutivi identici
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
                elif tid == 7:  # GeometryCollection prodotta dal ritaglio
                    self._emit(np.array([part], dtype=object), [rank], tx, ty, kind, polygons)

    def add_point(self, kind: int, rank: int, lat: float, lon: float, text: bytes):
        """Un punto con un nome (un paese, un campo di volo) nel tile che lo contiene."""
        tx = min(self.cols - 1, max(0, int((lon + 180.0) // self.tile)))
        ty = min(self.rows - 1, max(0, int((90.0 - lat) // self.tile)))
        u = int(min(65535, max(0, round((lon - self.lon(tx)) / self.tile * 65535))))
        v = int(min(65535, max(0, round((self.lat(ty) - lat) / self.tile * 65535))))
        self.points.setdefault((tx, ty), []).append((kind, int(rank), u, v, text))
        self.has_names = True

    def tile_bytes(self, tx: int, ty: int) -> bytes:
        # Nell'ordine di disegno; tra le strade prima le minori, così le
        # autostrade passano sopra. (L'ordinamento è stabile: a parità resta
        # l'ordine di arrivo, e la mappa per la flash esce identica a prima.)
        feats = sorted(self.features.get((tx, ty), []),
                       key=lambda f: (DRAW_ORDER[f[0]], -f[1] if f[0] == ROAD else 0))
        chunks = []
        for kind, rank, q in feats:
            # un anello o una linea non può superare 65535 punti: si spezza
            step = 65535
            for i in range(0, len(q), step - 1 if kind in LINES else step):
                part = q[i:i + step]
                if len(part) < (2 if kind in LINES else 3):
                    continue
                chunks.append(struct.pack("<BBH", kind, min(rank, 255), len(part)))
                chunks.append(part.astype("<u2").tobytes())
        # I nomi: il primo "punto" è la posizione, i seguenti sono il testo a
        # gruppi di quattro byte. Dal più importante, i campi di volo prima.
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


# Le strade di Natural Earth sono tracciate a grandi linee: più precisione di
# così (circa 50 m) sarebbe finta.
ROAD_TOLERANCE = 0.0005


def road_rank(p: dict) -> int:
    """0 autostrade e superstrade, 1 strade principali, 2 le altre; -1 = da scartare."""
    kind = str(p.get("type") or "")
    scale = int(p.get("scalerank") or 9)
    if kind.startswith("Ferry"):
        return -1
    if kind in ("Major Highway", "Beltway", "Bypass"):
        return 0 if int(p.get("expressway") or 0) or scale <= 4 else 1
    if kind == "Secondary Highway":
        return 1
    if kind == "Unknown":  # quasi tutta l'Asia: decide la scala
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
        # category 1 e 2 sono le linee in esercizio; il resto (in costruzione,
        # dismesse, traghetti ferroviari) non serve a orientarsi.
        keep = np.array([int(p.get("category") or 0) in (1, 2) for p in props])
        tiler.add_layer(shapely.simplify(geoms[keep], ROAD_TOLERANCE), RAIL, polygons=False)
    if cfg.get("roads"):
        geoms, props = load(cfg["roads"])
        ranks = np.array([road_rank(p) for p in props])
        keep = ranks >= 0
        tiler.add_layer(shapely.simplify(geoms[keep], ROAD_TOLERANCE), ROAD, ranks[keep], polygons=False)

    n = sum(len(v) for v in tiler.features.values())
    log(f"livello {cfg['tile_deg']:g}°: {len(tiler.features)} tile con geometria, "
        f"{len(tiler.base_land)} di sola terra, {n} elementi ({time.time() - t0:.0f} s)")
    return tiler


# ---------------------------------------------------------- places, airports ---


def device_text(s: str, max_bytes: int) -> bytes:
    """Maiuscole, senza segni che il font non ha, al più max_bytes in UTF-8."""
    out = []
    for ch in s.upper():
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


def build_places() -> bytes:
    _, props = load("ne_10m_populated_places")
    rows = []
    for p in props:
        name = p.get("name_it") or p.get("nameascii") or p.get("name") or ""
        lat, lon = p.get("latitude"), p.get("longitude")
        if not name or lat is None or lon is None:
            continue
        text = device_text(str(name), 22)
        if not text:
            continue
        rank = max(0, min(10, int(p.get("scalerank") or 0)))
        rows.append((rank, -float(p.get("pop_max") or 0), float(lat), float(lon), text))
    rows.sort()
    out = bytearray()
    for rank, _, lat, lon, text in rows:
        out += struct.pack("<iiBB22s", round(lat * 1e5), round(lon * 1e5), rank, 0, text)
    assert len(out) == len(rows) * PLACE_SIZE
    log(f"città: {len(rows)}")
    return bytes(out)


def build_airports() -> bytes:
    """Aeroporti con codice IATA. Il rango decide a quale zoom compaiono:
    2 = grandi e noti, 3 = grandi oppure medi noti, 4 = medi con voli di linea,
    6 = medi senza voli di linea, 8 = piccoli con voli di linea."""
    # Natural Earth elenca circa 900 aeroporti di rilievo: serve a ordinare per importanza.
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
    log(f"aeroporti: {len(rows)}")
    return bytes(out)


# Lo schermo è largo 128 pixel: un nome oltre i 18 caratteri non trova posto.
TOWN_NAME_CHARS = 18
SAINTS = [("SANT'", "S."), ("SANTA ", "S. "), ("SANTO ", "S. "), ("SAN ", "S. "), ("SAO ", "S. "),
          ("SAINTE-", "STE-"), ("SAINT-", "ST-"), ("SAINTE ", "STE. "), ("SAINT ", "ST. "), ("SANKT ", "ST. ")]
# Parole che non possono chiudere un nome accorciato ("CASTELNUOVO DI").
CONNECTORS = {"DEL", "DELLA", "DELLO", "DEI", "DEGLI", "DELLE", "DI", "DE", "DA", "SUL", "SULLA", "SULLO",
              "IN", "A", "AL", "ALLA", "NEL", "CON", "E", "ED", "LA", "LE", "LES", "DU", "DES", "SUR", "EN",
              "AN", "AM", "DER", "IM", "BEI", "ZU", "UND", "OF", "ON", "UPON", "THE", "AND", "Y", "VON", "VAN",
              "OB", "NAD", "POD", "NA", "DO", "DOS", "DAS", "VOR", "AUF", "UNTER", "AUX", "SOUS", "LOS",
              "LAS", "EL", "BY", "NEXT", "ST.", "S."}


def short_town_name(name: str) -> str:
    """Accorcia come fanno i cartelli: S. BENEDETTO DEL TRONTO diventa S. BENEDETTO."""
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
    # Un nome doppio tagliato a metà (ACILIA-CASTEL FUSANO-OSTIA ANTICA) si
    # ferma al primo dei due; uno troppo lungo senza spazi, al trattino.
    if cut and "-" in words[-1]:
        name = name[:name.rindex("-")]
    if len(name) > TOWN_NAME_CHARS and "-" in name[:TOWN_NAME_CHARS + 1]:
        name = name[:name.rindex("-", 0, TOWN_NAME_CHARS + 1)]
    return name


def town_text(name: str) -> bytes:
    return device_text(short_town_name(device_text(name, 80).decode("utf-8")), 22)


def town_importance(population: float) -> int:
    """Da 0 (le metropoli) a 255 (nessun abitante noto), in scala logaritmica:
    serve a mettere in fila i paesi di tile diversi."""
    return int(min(255, max(0, round(255 - 14.2 * math.log(max(population, 0) + 1)))))


def add_towns(tiler: Tiler) -> None:
    """I centri abitati di GeoNames, con i nomi italiani di Natural Earth per le
    città che li hanno (Parigi, Monaco di Baviera)."""
    with zipfile.ZipFile(fetch(GEONAMES_URL, "cities500.zip")) as z:
        lines = io.TextIOWrapper(z.open("cities500.txt"), encoding="utf-8").read().splitlines()
    towns = []   # [lat, lon, abitanti, testo]
    cells: dict[tuple[int, int], list[int]] = {}
    names = []   # per ogni paese, l'insieme dei suoi nomi (per riconoscere le città di Natural Earth)
    for line in lines:
        f = line.split("\t")
        if len(f) < 15 or f[7] in ("PPLX", "PPLH", "PPLQ", "PPLW", "PPLCH"):
            continue  # quartieri, luoghi abbandonati o scomparsi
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
        italian = town_text(str(p.get("name_it") or p.get("nameascii") or p.get("name") or ""))
        if lat is None or lon is None or not italian:
            continue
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
        if best >= 0:  # la stessa città: prende il nome italiano e la popolazione dell'area urbana
            towns[best][3] = italian
            towns[best][2] = max(towns[best][2], pop)
            renamed += 1
        else:
            towns.append([lat, lon, pop, italian])
            added += 1
    for lat, lon, pop, text in sorted(towns, key=lambda t: -t[2]):
        tiler.add_point(PLACE, town_importance(pop), lat, lon, text)
    log(f"paesi: {len(towns)} ({renamed} con il nome di Natural Earth, {added} solo lì)")


def add_airfields(tiler: Tiler) -> None:
    """I campi che l'elenco generale lascia fuori: aeroporti medi senza codice
    IATA (rango 6), piccoli con codice IATA ma senza voli di linea (9), piccoli
    con il solo codice ICAO (10). Quelli senza un vero codice restano fuori."""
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
                continue  # già nell'elenco generale, oppure eliporti, idroscali, chiusi
            if not code or not code.isascii():
                continue
            try:
                lat, lon = float(r["latitude_deg"]), float(r["longitude_deg"])
            except (KeyError, ValueError):
                continue
            tiler.add_point(AIRFIELD, rank, lat, lon, code.encode("ascii"))
            n += 1
    log(f"campi di volo minori: {n}")


# ------------------------------------------------------------------- output ---


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--card", action="store_true",
                    help="la mappa per la scheda SD: strade, ferrovie, paesi e campi di volo minori")
    ap.add_argument("--out", default=None)
    args = ap.parse_args()
    lods = CARD_LODS if args.card else LODS
    if args.out is None:
        args.out = str(HERE.parents[1] / "out" / ("basemap-card.prmap" if args.card else "basemap.prmap"))

    tilers = [build_lod(cfg) for cfg in lods]
    for cfg, t in zip(lods, tilers):
        if cfg.get("names"):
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
    out += struct.pack("<4sHHIIIIII", b"PRBM", 1, len(lods), places_offset, len(places) // PLACE_SIZE,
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
    log(f"scritto {path}: {file_size / 1e6:.2f} MB (tile più grande {sizes[0] / 1024:.0f} KB, "
        f"il centesimo {sizes[min(99, len(sizes) - 1)] / 1024:.0f} KB)")


if __name__ == "__main__":
    main()
