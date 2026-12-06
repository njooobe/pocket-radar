#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# dependencies = ["bleak>=0.22", "dbus-fast", "pyserial"]
# ///
"""Telefono finto: fa dal PC quello che fa l'app Android, per provare il
dispositivo senza telefono. Segue protocol/ble-protocol.md.

  fakephone.py                             si collega, si presenta, serve aerei e tratte
  fakephone.py --serial /dev/ttyACM0       legge il codice di abbinamento dal log USB
  fakephone.py --passkey 123456            oppure lo riceve qui
  fakephone.py --place 45.4642 9.19 MILANO --place 41.9 12.5 ROMA   sostituisce i luoghi
  fakephone.py --wifi-add "rete" "password"   (anche --wifi-remove "rete", --wifi-clear)
  fakephone.py --follow 45.07 7.69         segue il telefono, che dice di essere lì
  fakephone.py --set brightness=30 --set timeout=60
  fakephone.py --duration 30               si scollega dopo 30 secondi (0 = subito dopo la configurazione)

Funziona su Linux con BlueZ.
"""
import argparse
import asyncio
import json
import math
import re
import struct
import sys
import time
import urllib.error
import urllib.request

from bleak import BleakClient, BleakScanner

SERVICE = "7a1e0001-5c1d-4e8a-9b6f-2d3c4b5a6978"
RX = "7a1e0002-5c1d-4e8a-9b6f-2d3c4b5a6978"
TX = "7a1e0003-5c1d-4e8a-9b6f-2d3c4b5a6978"

HELLO, TRAFFIC, ROUTE, CONFIG_SET, CONFIG_GET, LOCATION = 1, 2, 3, 4, 5, 6
STATUS, VIEW, ROUTE_REQ, CONFIG = 0x81, 0x82, 0x83, 0x84
FIRST, LAST = 1, 2

TLV = {"brightness": (1, "B"), "timeout": (2, "<H"), "refresh": (3, "B"), "units": (4, "B"),
       "filter": (5, "B"), "zoom": (6, "B"), "active": (7, "B"), "volume": (11, "B"), "alerts": (12, "B"), "phone": (13, "B"), "dim": (14, "B")}
TLV_NAMES = {1: "luminosità", 2: "spegnimento", 3: "aggiornamento", 4: "unità", 5: "filtro", 6: "zoom",
             7: "luogo attivo", 8: "(svuota luoghi)", 9: "luogo", 10: "fuso", 11: "volume", 12: "avvisi", 13: "bluetooth sempre", 14: "attenua", 18: "rete"}


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


def e5(deg: float) -> int:
    return round(deg * 1e5)


def text(s: str, n: int) -> bytes:
    """Campo di testo a lunghezza fissa: UTF-8, tagliato senza spezzare un carattere."""
    raw = s.encode("utf-8")[:n].decode("utf-8", "ignore").encode("utf-8")
    return raw.ljust(n, b"\0")


# ---------------------------------------------------------------- codec ------

def aircraft_record(ac: dict) -> bytes | None:
    """Un aereo nel formato di adsb.lol -> 44 byte, o None se non ha posizione."""
    if "lat" not in ac or "lon" not in ac:
        return None
    hexs = str(ac.get("hex", "0"))
    field = int(hexs.lstrip("~"), 16) & 0xFFFFFF
    if hexs.startswith("~"):
        field |= 1 << 24
    alt = ac.get("alt_baro", ac.get("alt_geom", 0))
    ground = alt == "ground"
    if ground:
        field |= 1 << 31
        alt = 0
    track = ac.get("track", ac.get("true_heading"))
    if track is not None:
        field |= 1 << 30
    rate = ac.get("baro_rate", ac.get("geom_rate", 0)) or 0
    cat = ac.get("category", "")
    try:
        category = int(cat, 16) if cat else 0
    except ValueError:
        category = 0
    clamp = lambda v, lo, hi: max(lo, min(hi, round(v)))
    return struct.pack(
        "<IiihHHhBB4s8s9sB", field, e5(ac["lat"]), e5(ac["lon"]),
        clamp(float(alt or 0) / 25, -32768, 32767), clamp(float(ac.get("gs", 0) or 0) * 10, 0, 65535),
        clamp((float(track or 0) % 360) * 100, 0, 35999), clamp(rate, -32768, 32767), category,
        clamp(float(ac.get("seen_pos", 0) or 0) * 10, 0, 255),
        text(str(ac.get("t", "")), 4), text(str(ac.get("flight", "")).strip(), 8), text(str(ac.get("r", "")), 9), {"7500": 1, "7600": 2, "7700": 3}.get(str(ac.get("squawk", "")), 0))


MAX_AIRCRAFT = 800  # quanti ne tiene il dispositivo


def traffic_messages(aircraft: list[dict], per_message: int = 100, center: tuple[float, float] | None = None) -> list[bytes]:
    with_position = [ac for ac in aircraft if "lat" in ac and "lon" in ac]
    if center and len(with_position) > MAX_AIRCRAFT:
        # Come l'app: se sono troppi restano i più vicini al centro della vista.
        lat0, lon0 = center
        k = math.cos(math.radians(lat0))
        with_position.sort(key=lambda ac: (ac["lat"] - lat0) ** 2 + (((ac["lon"] - lon0 + 180) % 360 - 180) * k) ** 2)
    records = [r for r in map(aircraft_record, with_position) if r][:MAX_AIRCRAFT]
    if not records:
        return [bytes([TRAFFIC, FIRST | LAST, 0])]
    out = []
    for i in range(0, len(records), per_message):
        chunk = records[i:i + per_message]
        flags = (FIRST if i == 0 else 0) | (LAST if i + per_message >= len(records) else 0)
        out.append(bytes([TRAFFIC, flags, len(chunk)]) + b"".join(chunk))
    return out


def decode_config(body: bytes) -> list[str]:
    out, i = [], 0
    while i + 2 <= len(body):
        tag, n = body[i], body[i + 1]
        v = body[i + 2:i + 2 + n]
        i += 2 + n
        name = TLV_NAMES.get(tag, f"etichetta {tag}")
        if tag == 9 and n >= 9:
            lat, lon = struct.unpack_from("<ii", v)
            out.append(f"{name}: {v[8:].decode('ascii', 'replace')} {lat / 1e5:.4f} {lon / 1e5:.4f}")
        elif tag in (10, 18):
            out.append(f"{name}: {v.decode('utf-8', 'replace')}")
        elif tag == 2:
            out.append(f"{name}: {struct.unpack('<H', v)[0]}")
        elif n == 1:
            out.append(f"{name}: {v[0]}")
        else:
            out.append(name)
    return out


def config_set(args) -> bytes | None:
    body = b""
    for item in args.set or []:
        key, _, value = item.partition("=")
        if key == "tz":
            raw = value.encode()
            body += bytes([10, len(raw)]) + raw
            continue
        tag, fmt = TLV[key]
        raw = struct.pack(fmt, int(value))
        body += bytes([tag, len(raw)]) + raw
    if args.place:
        body += bytes([8, 0])
        for lat, lon, name in args.place:
            raw = struct.pack("<ii", e5(float(lat)), e5(float(lon))) + name.upper().encode("ascii", "replace")[:12]
            body += bytes([9, len(raw)]) + raw
        body += bytes([7, 1, 0])
    if args.wifi_clear:
        body += bytes([16, 0])
    for ssid, password in args.wifi_add or []:
        s, p = ssid.encode(), password.encode()
        body += bytes([17, 1 + len(s) + len(p), len(s)]) + s + p
    for ssid in args.wifi_remove or []:
        body += bytes([19, len(ssid.encode())]) + ssid.encode()
    if args.follow:
        body += bytes([7, 1, 255])
    return bytes([CONFIG_SET]) + body if body else None


# ------------------------------------------------------------- internet ------

def wait_from_headers(retry_after: str | None, reset: str | None) -> int:
    """Quanto aspettare secondo la risposta (come pr::waitFromHeaders): 0 se non lo dice."""
    for text in (retry_after, reset):
        m = re.match(r"\s*(\d{1,10})\s*(?:[,;]|$)", text or "")
        if m:
            v = int(m.group(1))
            if v >= 1_000_000_000:  # un istante in secondi Unix
                v = max(0, v - int(time.time()))
            if 0 < v <= 0xFFFFFFFF:
                return v
    return 0


def http_json(url: str):
    req = urllib.request.Request(url, headers={"User-Agent": "pocket-radar-fakephone/0.2"})
    try:
        with urllib.request.urlopen(req, timeout=10) as r:
            return json.load(r)
    except urllib.error.HTTPError as e:
        return {"_error": str(e), "_status": e.code,
                "_wait": wait_from_headers(e.headers.get("Retry-After"), e.headers.get("X-RateLimit-Reset"))}
    except Exception as e:  # rete assente, risposta non valida
        return {"_error": str(e), "_status": 0, "_wait": 0}


# Gli stessi servizi del firmware e dell'app, nello stesso ordine e con le stesse
# regole (firmware/components/core/include/pr/providers.h): si chiede al primo
# che non è a riposo. Chi risponde 429 resta a riposo quanto chiede (un quarto
# d'ora se non lo dice, al più un giorno); chi sbaglia tre volte di fila, un minuto.
PROVIDERS = [
    ("adsb.fi", "https://opendata.adsb.fi/api/v3/lat/{lat:.4f}/lon/{lon:.4f}/dist/{nm}"),
    ("adsb.lol", "https://api.adsb.lol/v2/point/{lat:.4f}/{lon:.4f}/{nm}"),
]
rest_until = [0.0] * len(PROVIDERS)
failures = [0] * len(PROVIDERS)


def fetch_aircraft(lat: float, lon: float, radius_nm: int) -> list[dict] | None:
    now = time.monotonic()
    p = next((i for i in range(len(PROVIDERS)) if now >= rest_until[i]), None)
    if p is None:
        return None  # tutti chiedono di aspettare
    name, url = PROVIDERS[p]
    data = http_json(url.format(lat=lat, lon=lon, nm=min(max(radius_nm, 1), 250)))
    if "_error" not in data and ("ac" in data or "aircraft" in data):
        failures[p] = 0
        return data.get("ac") or data.get("aircraft") or []
    if data.get("_status") == 429:
        wait = min(max(data.get("_wait") or 15 * 60, 10), 24 * 3600)
        rest_until[p] = now + wait
        failures[p] = 0
        log(f"{name}: troppe richieste, lo lascio stare per {wait // 60} minuti")
    else:
        log(f"aerei non scaricati da {name}:", data.get("_error", "risposta senza elenco di aerei"))
        failures[p] += 1
        if failures[p] >= 3:
            failures[p] = 0
            rest_until[p] = now + 60
            log(f"{name}: tre errori di fila, lo lascio stare per un minuto")
    return None


def fetch_route(callsign: str) -> bytes:
    data = http_json(f"https://api.adsbdb.com/v0/callsign/{callsign}")
    route = (data.get("response") or {}) if isinstance(data.get("response"), dict) else {}
    fr = route.get("flightroute") or {}
    origin, dest = fr.get("origin") or {}, fr.get("destination") or {}
    found = bool(origin.get("iata_code") and dest.get("iata_code"))
    coords = [origin.get("latitude"), origin.get("longitude"), dest.get("latitude"), dest.get("longitude")]
    return route_message(callsign, found, origin.get("iata_code", ""), dest.get("iata_code", ""),
                         origin.get("municipality", "").upper(), dest.get("municipality", "").upper(),
                         (fr.get("airline") or {}).get("name", ""), coords)


def route_message(callsign, found, origin, dest, origin_city, dest_city, airline, coords=None) -> bytes:
    """coords: [from lat, from lon, to lat, to lon], or None when the airports' positions are not known."""
    has_coords = bool(found and coords and all(isinstance(c, (int, float)) for c in coords))
    flags = (1 if found else 0) | (2 if has_coords else 0)
    tail = struct.pack("<4i", *(e5(c) for c in coords)) if has_coords else bytes(16)
    return (bytes([ROUTE, flags]) + text(callsign, 8) + text(origin, 4) + text(dest, 4) +
            text(origin_city, 16) + text(dest_city, 16) + text(airline, 16) + tail)


# -------------------------------------------------------- pairing (BlueZ) ----

async def register_agent(get_passkey):
    """Registra un agente BlueZ che fornisce il codice di abbinamento."""
    from dbus_fast import BusType
    from dbus_fast.aio import MessageBus
    from dbus_fast.service import ServiceInterface, method

    class Agent(ServiceInterface):
        def __init__(self):
            super().__init__("org.bluez.Agent1")

        @method()
        def Release(self):
            pass

        @method()
        async def RequestPasskey(self, device: "o") -> "u":
            key = await get_passkey()
            log(f"abbinamento: invio il codice {key:06d}")
            return key

        @method()
        def DisplayPasskey(self, device: "o", passkey: "u", entered: "q"):
            pass

        @method()
        def RequestConfirmation(self, device: "o", passkey: "u"):
            pass

        @method()
        def RequestAuthorization(self, device: "o"):
            pass

        @method()
        def AuthorizeService(self, device: "o", uuid: "s"):
            pass

        @method()
        def Cancel(self):
            log("abbinamento annullato")

    bus = await MessageBus(bus_type=BusType.SYSTEM).connect()
    path = "/pocketradar/agent"
    bus.export(path, Agent())
    intro = await bus.introspect("org.bluez", "/org/bluez")
    manager = bus.get_proxy_object("org.bluez", "/org/bluez", intro).get_interface("org.bluez.AgentManager1")
    await manager.call_register_agent(path, "KeyboardDisplay")
    await manager.call_request_default_agent(path)
    return bus


def passkey_source(args):
    """Restituisce una coroutine che produce il codice a sei cifre."""
    if args.passkey is not None:
        async def fixed():
            return args.passkey
        return fixed
    if args.serial:
        import serial
        port = serial.Serial(args.serial, 115200, timeout=0.2)

        def wait_for_code() -> int:
            buf, end = b"", time.monotonic() + 30
            while time.monotonic() < end:
                buf += port.read(4096)
                found = re.findall(rb"pairing code (\d{6})", buf)
                if found:
                    return int(found[-1])
            raise TimeoutError("nessun codice di abbinamento nel log del dispositivo")

        async def from_serial():
            return await asyncio.get_running_loop().run_in_executor(None, wait_for_code)
        return from_serial

    async def ask():
        return int(await asyncio.get_running_loop().run_in_executor(None, input, "codice sul display: "))
    return ask


# ----------------------------------------------------------------- link ------

class Phone:
    def __init__(self, client: BleakClient, args):
        self.client = client
        self.args = args
        self.partial = b""
        self.inbox: asyncio.Queue[bytes] = asyncio.Queue()
        self.view = None
        self.greeted = False  # il dispositivo ha risposto a Hello
        self.stats = {"snapshots": 0, "aircraft": 0, "routes": 0}

    def on_packet(self, _char, data: bytearray):
        if not data:
            return
        if data[0] & FIRST:
            self.partial = b""
        self.partial += bytes(data[1:])
        if data[0] & LAST:
            self.inbox.put_nowait(self.partial)
            self.partial = b""

    async def send(self, message: bytes):
        chunk = max(self.client.mtu_size - 4, 16)
        for i in range(0, max(len(message), 1), chunk):
            flags = (FIRST if i == 0 else 0) | (LAST if i + chunk >= len(message) else 0)
            await self.client.write_gatt_char(RX, bytes([flags]) + message[i:i + chunk], response=False)

    async def handle(self, msg: bytes):
        kind = msg[0]
        if kind == STATUS and len(msg) >= 7:
            self.greeted = True
            battery = "sconosciuta" if msg[5] == 255 else f"{msg[5]}%"
            log(f"stato: protocollo {msg[1]}, firmware {msg[2]}.{msg[3]}.{msg[4]}, batteria {battery}, "
                f"wifi {'sì' if msg[6] & 1 else 'no'}, mappa {'sì' if msg[6] & 4 else 'no'}"
                + (": il telefono non serve, il dispositivo spegne il Bluetooth" if msg[6] & 128 else ""))
        elif kind == VIEW and len(msg) >= 13:
            lat, lon, radius, refresh, flags = struct.unpack_from("<iiHBB", msg, 1)
            self.view = {"lat": lat / 1e5, "lon": lon / 1e5, "radius": radius, "refresh": refresh,
                         "traffic": bool(flags & 1), "follow": bool(flags & 2)}
            log(f"vista: {self.view['lat']:.4f} {self.view['lon']:.4f} raggio {radius} NM, ogni {refresh} s, "
                f"aerei dal telefono: {'sì' if flags & 1 else 'no'}, segue il telefono: {'sì' if flags & 2 else 'no'}")
            if self.view["follow"] and self.args.follow:
                await self.send_location()
        elif kind == ROUTE_REQ and len(msg) >= 9:
            callsign = msg[1:9].rstrip(b"\0").decode("ascii", "replace")
            answer = await asyncio.get_running_loop().run_in_executor(None, fetch_route, callsign)
            await self.send(answer)
            self.stats["routes"] += 1
            log(f"tratta {callsign}: {'trovata' if answer[1] else 'sconosciuta'}")
        elif kind == CONFIG:
            log("impostazioni: " + "; ".join(decode_config(msg[1:])))
        else:
            log(f"messaggio {kind:#x} sconosciuto ({len(msg)} byte)")

    async def send_location(self):
        lat, lon = map(float, self.args.follow)
        await self.send(struct.pack("<Bii", LOCATION, e5(lat), e5(lon)))
        log(f"posizione inviata: {lat:.4f} {lon:.4f}")

    async def traffic_loop(self):
        while True:
            v = self.view
            if not v or not v["traffic"] or not v["refresh"] or self.args.no_traffic:
                await asyncio.sleep(0.5)
                continue
            aircraft = await asyncio.get_running_loop().run_in_executor(
                None, fetch_aircraft, v["lat"], v["lon"], v["radius"])
            if aircraft is not None:
                t0 = time.monotonic()
                messages = traffic_messages(aircraft, center=(v["lat"], v["lon"]))
                for m in messages:
                    await self.send(m)
                self.stats["snapshots"] += 1
                self.stats["aircraft"] = sum(m[2] for m in messages)
                log(f"aerei inviati: {self.stats['aircraft']} in {(time.monotonic() - t0) * 1000:.0f} ms")
            await asyncio.sleep(v["refresh"])

    async def hello_loop(self):
        # Subito dopo il primo abbinamento il canale può non essere ancora cifrato
        # e il dispositivo scarta le scritture: Hello si ripete finché non risponde.
        while not self.greeted:
            await self.send(struct.pack("<BBIh", HELLO, 1, int(time.time()), -time.timezone // 60))
            await asyncio.sleep(2)

    async def run(self):
        await self.client.start_notify(TX, self.on_packet)
        tasks = [asyncio.create_task(self.hello_loop())]
        configured = False
        end = time.monotonic() + self.args.duration if self.args.duration is not None else None
        try:
            while end is None or time.monotonic() < end + 1.5:
                if self.greeted and not configured:
                    configured = True
                    cfg = config_set(self.args)
                    if cfg:
                        await self.send(cfg)
                        log("configurazione inviata")
                    tasks.append(asyncio.create_task(self.traffic_loop()))
                try:
                    msg = await asyncio.wait_for(self.inbox.get(), timeout=0.5)
                except asyncio.TimeoutError:
                    if not self.client.is_connected:
                        log("collegamento caduto")
                        return 1
                    continue
                await self.handle(msg)
        finally:
            for t in tasks:
                t.cancel()
        return 0 if self.greeted else 1


def self_test(path: str) -> int:
    """Confronta la codifica di questo file con i vettori generati dal firmware."""
    with open(path, encoding="utf-8") as f:
        v = json.load(f)
    checks = {
        "aircraft": aircraft_record({k: x for k, x in v["aircraft"].items() if k != "bytes"}).hex(),
        "aircraftOnGround": aircraft_record({k: x for k, x in v["aircraftOnGround"].items() if k != "bytes"}).hex(),
        "location": struct.pack("<Bii", LOCATION, e5(v["location"]["lat"]), e5(v["location"]["lon"])).hex(),
        "hello": struct.pack("<BBIh", HELLO, 1, v["hello"]["unixTime"], v["hello"]["tzOffsetMin"]).hex(),
    }
    r = v["route"]
    checks["route"] = route_message(r["callsign"], True, r["from"], r["to"], r["fromName"], r["toName"], r["airline"],
                                    [r["fromLat"], r["fromLon"], r["toLat"], r["toLon"]]).hex()
    r = v["routeNoAirports"]
    checks["routeNoAirports"] = route_message(r["callsign"], True, r["from"], r["to"], r["fromName"], r["toName"],
                                              r["airline"]).hex()
    failed = [name for name, got in checks.items() if got != v[name]["bytes"]]
    lat, lon, radius, refresh, flags = struct.unpack_from("<iiHBB", bytes.fromhex(v["view"]["bytes"]), 1)
    if (lat, lon, radius, refresh, flags) != (e5(v["view"]["lat"]), e5(v["view"]["lon"]), 66, 8, 3):
        failed.append("view")
    if len(decode_config(bytes.fromhex(v["settings"]["bytes"]))) != 15:
        failed.append("settings")
    print("vettori del protocollo:", "tutti uguali" if not failed else f"DIVERSI: {failed}")
    return 1 if failed else 0


async def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--name", default="Pocket Radar")
    ap.add_argument("--address", help="indirizzo Bluetooth, se si vuole saltare la ricerca")
    ap.add_argument("--serial", help="porta USB del dispositivo, per leggere il codice di abbinamento")
    ap.add_argument("--passkey", type=int)
    ap.add_argument("--duration", type=float, help="secondi prima di scollegarsi (predefinito: fino a Ctrl+C)")
    ap.add_argument("--place", nargs=3, action="append", metavar=("LAT", "LON", "NOME"))
    ap.add_argument("--wifi-add", nargs=2, action="append", metavar=("RETE", "PASSWORD"))
    ap.add_argument("--wifi-clear", action="store_true")
    ap.add_argument("--wifi-remove", action="append", metavar="RETE")
    ap.add_argument("--follow", nargs=2, metavar=("LAT", "LON"))
    ap.add_argument("--set", action="append", metavar="CHIAVE=VALORE",
                    help="brightness, timeout, refresh, units, filter, zoom, active, tz")
    ap.add_argument("--no-traffic", action="store_true", help="non inviare aerei anche se richiesti")
    ap.add_argument("--self-test", metavar="VETTORI", help="verifica la codifica con protocol/test-vectors.json ed esce")
    args = ap.parse_args()
    if args.self_test:
        return self_test(args.self_test)

    bus = await register_agent(passkey_source(args))
    try:
        target = args.address
        if not target:
            log("cerco il dispositivo…")
            device = await BleakScanner.find_device_by_filter(
                lambda d, ad: SERVICE in (ad.service_uuids or []) or d.name == args.name, timeout=15)
            if not device:
                log("dispositivo non trovato: è acceso? un altro telefono è già collegato?")
                return 2
            target = device
            log(f"trovato {device.name} ({device.address})")
        async with BleakClient(target, timeout=45) as client:
            backend = getattr(client, "_backend", None)
            if hasattr(backend, "_acquire_mtu"):  # BlueZ: senza questo bleak riporta sempre 23
                try:
                    await backend._acquire_mtu()
                except Exception:
                    pass
            log(f"collegato, pacchetti da {client.mtu_size} byte")
            return await Phone(client, args).run()
    finally:
        bus.disconnect()


if __name__ == "__main__":
    try:
        sys.exit(asyncio.run(main()))
    except KeyboardInterrupt:
        sys.exit(0)
