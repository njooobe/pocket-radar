#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# dependencies = ["bleak>=0.22", "dbus-fast", "pyserial"]
# ///
"""Fake phone: does from the computer what the Android app does, to test the
device without a phone. Follows protocol/ble-protocol.md.

  fakephone.py                             connects, says hello, serves aircraft and routes
  fakephone.py --serial /dev/ttyACM0       reads the pairing code from the USB log
  fakephone.py --passkey 123456            or takes it here
  fakephone.py --place 45.4642 9.19 MILAN --place 41.9 12.5 ROME   replaces the places
  fakephone.py --wifi-add "network" "password"   (also --wifi-remove "network", --wifi-clear)
  fakephone.py --follow 45.07 7.69         the view follows the phone, which says it is there
  fakephone.py --set brightness=30 --set timeout=60 --set lang=1
  fakephone.py --duration 30               disconnects after 30 seconds (0 = right after the settings)
  fakephone.py --card                      what is on the SD card
  fakephone.py --card-do format            (also eject, mount, install, cancel, delete NAME; download:
                                           the device fetches what the project's list has new)
  fakephone.py --send-file out/basemap-card.prmap basemap.prmap   sends a file to the card

Works on Linux with BlueZ.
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
import zlib

from bleak import BleakClient, BleakScanner

SERVICE = "7a1e0001-5c1d-4e8a-9b6f-2d3c4b5a6978"
RX = "7a1e0002-5c1d-4e8a-9b6f-2d3c4b5a6978"
TX = "7a1e0003-5c1d-4e8a-9b6f-2d3c4b5a6978"

HELLO, TRAFFIC, ROUTE, CONFIG_SET, CONFIG_GET, LOCATION = 1, 2, 3, 4, 5, 6
FILE_BEGIN, FILE_DATA, CARD_ASK = 7, 8, 9
STATUS, VIEW, ROUTE_REQ, CONFIG, FILE_STATE, CARD_INFO = 0x81, 0x82, 0x83, 0x84, 0x85, 0x86
FIRST, LAST = 1, 2

CARD_ACTIONS = {"info": 0, "cancel": 1, "delete": 2, "format": 3, "eject": 4, "mount": 5, "install": 6,
                "download": 7}
RECEIVING, RESEND, DONE, UNKNOWN = 0, 1, 2, 10
FILE_STATUS = ["receiving", "resend", "done", "checksum differs", "no card", "card full", "write error",
               "bad name", "cancelled", "busy", "unknown", "no answer (the list or the file did not come)"]
CARD_STATES = ["none", "unreadable (not FAT32)", "ready", "ejected"]
PLACE_NAME_BYTES = 22  # as long as a name on the device's map

TLV = {"brightness": (1, "B"), "timeout": (2, "<H"), "refresh": (3, "B"), "units": (4, "B"),
       "filter": (5, "B"), "zoom": (6, "B"), "active": (7, "B"), "volume": (11, "B"), "alerts": (12, "B"), "phone": (13, "B"), "dim": (14, "<H"),
       "lang": (15, "B"), "off": (20, "<H"), "trails": (21, "B"),
       "runways": (22, "B"), "relief": (23, "B")}
TLV_NAMES = {1: "brightness", 2: "sleep after", 3: "refresh", 4: "units", 5: "filter", 6: "zoom",
             7: "active place", 8: "(clear places)", 9: "place", 10: "time zone", 11: "volume", 12: "alerts",
             13: "bluetooth always", 14: "dim after", 15: "language", 18: "network", 20: "off after", 21: "trails",
             22: "runways", 23: "relief"}


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


def utf8_prefix(text: str, size: int) -> bytes:
    """text in UTF-8, cut to at most size bytes without cutting a letter in half."""
    out = b""
    for ch in text:
        enc = ch.encode("utf-8")
        if len(out) + len(enc) > size:
            break
        out += enc
    return out


def e5(deg: float) -> int:
    return round(deg * 1e5)


def text(s: str, n: int) -> bytes:
    """A text field of fixed length: UTF-8, cut without splitting a character."""
    raw = s.encode("utf-8")[:n].decode("utf-8", "ignore").encode("utf-8")
    return raw.ljust(n, b"\0")


# ---------------------------------------------------------------- codec ------

def aircraft_record(ac: dict) -> bytes | None:
    """An aircraft in adsb.lol's format -> 44 bytes, or None without a position."""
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


MAX_AIRCRAFT = 800  # how many the device keeps


def traffic_messages(aircraft: list[dict], per_message: int = 100, center: tuple[float, float] | None = None) -> list[bytes]:
    with_position = [ac for ac in aircraft if "lat" in ac and "lon" in ac]
    if center and len(with_position) > MAX_AIRCRAFT:
        # As the app does: when there are too many, the closest to the centre of the view stay.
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


def file_begin(name: str, size: int, crc: int) -> bytes:
    return struct.pack("<B16sII", FILE_BEGIN, text(name, 16), size, crc)


def file_data(offset: int, data: bytes) -> bytes:
    return struct.pack("<BI", FILE_DATA, offset) + data


def card_ask(action: str, name: str = "") -> bytes:
    return struct.pack("<BB16s", CARD_ASK, CARD_ACTIONS[action], text(name, 16))


def decode_file_state(msg: bytes) -> dict | None:
    if len(msg) < 34:
        return None
    name, size, nxt, written, window, status = struct.unpack_from("<16sIIIIB", msg, 1)
    return {"name": name.rstrip(b"\0").decode("utf-8", "replace"), "size": size, "next": nxt, "written": written,
            "window": window, "status": status}


def decode_card_info(msg: bytes) -> dict | None:
    if len(msg) < 27:
        return None
    state, size_mb, free_mb, firmware, count = struct.unpack_from("<BII16sB", msg, 1)
    at = 27 + 20 * count  # after the files the message announces: the ones the firmware downloads
    count = min(count, (len(msg) - 27) // 20)  # a shorter message lists fewer files
    files = [struct.unpack_from("<16sI", msg, 27 + 20 * i) for i in range(count)]
    data = []
    if len(msg) > at:
        for i in range(min(msg[at], (len(msg) - at - 1) // 27)):
            n, fmt, sz, crc, known = struct.unpack_from("<16sHIIB", msg, at + 1 + 27 * i)
            data.append({"name": n.rstrip(b"\0").decode("utf-8", "replace"), "format": fmt, "size": sz, "crc": crc,
                         "crcKnown": bool(known & 1)})
    return {"state": state, "sizeMb": size_mb, "freeMb": None if free_mb == 0xFFFFFFFF else free_mb,
            "firmware": firmware.rstrip(b"\0").decode("utf-8", "replace"),
            "files": [{"name": n.rstrip(b"\0").decode("utf-8", "replace"), "size": sz} for n, sz in files],
            "data": data}


def describe_card(c: dict) -> str:
    state = CARD_STATES[c["state"]] if c["state"] < len(CARD_STATES) else f"state {c['state']}"
    parts = [f"card {state}"]
    if c["sizeMb"]:
        parts.append(f"{c['sizeMb']} MB" + (f", {c['freeMb']} MB free" if c["freeMb"] is not None else ""))
    if c["firmware"]:
        parts.append(f"firmware {c['firmware']} to install")
    files = ", ".join(f"{f['name']} {f['size']}" for f in c["files"])
    data = ", ".join(
        f"{d['name']} (format {d['format']}): " + ("not there" if not d["size"] else
                                                  f"{d['size']} bytes" + (f", crc {d['crc']:08x}" if d["crcKnown"] else ""))
        for d in c["data"])
    return "; ".join(parts) + (f"; files: {files}" if files else "; no files") + (f"; downloads {data}" if data else "")


class FileSender:
    """The phone's side of sending a file to the card, by the rules of
    android/.../ble/FileSender.kt. With `drop_every` > 0 one piece in so many
    is skipped on purpose, the first time through, to test the resends."""

    STALL_S = 5.0  # without news for this long, the file is announced again

    def __init__(self, phone, path: str, name: str, drop_every: int = 0):
        with open(path, "rb") as f:
            self.data = f.read()
        self.phone, self.name, self.drop_every = phone, name, drop_every
        self.size, self.crc = len(self.data), zlib.crc32(self.data)
        self.phase = "announced"
        self.sent = self.written = self.window = 0
        self.resumed_at = None  # what the card already had when this run began
        self.result = None
        self.changed = asyncio.Event()
        self.dropped: set[int] = set()
        self.resends = 0

    def on_state(self, st: dict):
        if self.phase == "finished":
            return
        if st["status"] == UNKNOWN:  # the device lost track of it (it restarted)
            self.phase = "announce again"
        elif st["name"] == self.name and st["size"] == self.size:
            self.written, self.window = st["written"], st["window"]
            if st["status"] == RECEIVING:
                if self.phase == "announced":
                    self.phase, self.sent = "sending", st["next"]
                    if self.resumed_at is None:
                        self.resumed_at = st["written"]
                    if st["next"]:
                        log(f"the device already has {st['next']} bytes ({st['written']} on the card): going on from there")
            elif st["status"] == RESEND:
                self.phase, self.sent = "sending", st["next"]
                self.resends += 1
            else:
                self.phase, self.result = "finished", st["status"]
        self.changed.set()

    def moved(self) -> int:
        """Bytes this run put on the card: not those already there, nor those of a cancelled rest."""
        return self.written - (self.resumed_at or 0)

    async def run(self) -> bool:
        piece = max(self.phone.client.mtu_size - 9, 16)  # one message per packet
        log(f"sending {self.name}: {self.size} bytes, crc32 {self.crc:08x}, pieces of {piece}")
        await self.phone.send(file_begin(self.name, self.size, self.crc))
        t0 = last_print = time.monotonic()
        count = 0
        while self.phase != "finished":
            if self.phase == "announce again":
                self.phase = "announced"
                await self.phone.send(file_begin(self.name, self.size, self.crc))
            while self.phase == "sending" and self.sent < min(self.size, self.written + self.window):
                n = min(piece, min(self.size, self.written + self.window) - self.sent)
                count += 1
                if self.drop_every and count % self.drop_every == 0 and self.sent not in self.dropped:
                    self.dropped.add(self.sent)  # lost on purpose: the device must ask for it again
                else:
                    await self.phone.send(file_data(self.sent, self.data[self.sent:self.sent + n]))
                self.sent += n
            if time.monotonic() - last_print >= 2:
                last_print = time.monotonic()
                speed = self.moved() / max(last_print - t0, 1e-3) / 1024
                log(f"  {self.name}: {self.written * 100 // max(self.size, 1)}%, {self.written // 1024} KB, {speed:.1f} KB/s")
            try:
                await asyncio.wait_for(self.changed.wait(), timeout=self.STALL_S)
                self.changed.clear()
            except asyncio.TimeoutError:
                if not self.phone.client.is_connected:
                    log("link lost while sending")
                    return False
                log("no news from the device: announcing the file again")
                self.phase = "announce again"
        seconds = time.monotonic() - t0
        log(f"{self.name}: {FILE_STATUS[self.result] if self.result < len(FILE_STATUS) else self.result} in "
            f"{seconds:.1f} s ({self.moved() / max(seconds, 1e-3) / 1024:.1f} KB/s), resends asked by the device: "
            f"{self.resends}, pieces dropped on purpose: {len(self.dropped)}")
        return self.result == DONE


def decode_config(body: bytes) -> list[str]:
    out, i = [], 0
    while i + 2 <= len(body):
        tag, n = body[i], body[i + 1]
        v = body[i + 2:i + 2 + n]
        i += 2 + n
        name = TLV_NAMES.get(tag, f"tag {tag}")
        if tag == 9 and n >= 9:
            lat, lon = struct.unpack_from("<ii", v)
            out.append(f"{name}: {v[8:].decode('utf-8', 'replace')} {lat / 1e5:.4f} {lon / 1e5:.4f}")
        elif tag in (10, 18):
            out.append(f"{name}: {v.decode('utf-8', 'replace')}")
        elif tag in (2, 14, 20) and n == 2:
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
            raw = struct.pack("<ii", e5(float(lat)), e5(float(lon))) + utf8_prefix(name.upper(), PLACE_NAME_BYTES)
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
    """How long the answer says to wait (as pr::waitFromHeaders does): 0 when it does not say."""
    for text in (retry_after, reset):
        m = re.match(r"\s*(\d{1,10})\s*(?:[,;]|$)", text or "")
        if m:
            v = int(m.group(1))
            if v >= 1_000_000_000:  # a moment in Unix seconds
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
    except Exception as e:  # no network, a bad answer
        return {"_error": str(e), "_status": 0, "_wait": 0}


# The same services as the firmware and the app, in the same order and by the
# same rules (firmware/components/core/include/pr/providers.h): the first one not
# resting is asked. One that answers 429 rests as long as it asks (a quarter of
# an hour if it does not say, a day at most); one that fails three times in a
# row rests a minute.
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
        return None  # all of them ask to wait
    name, url = PROVIDERS[p]
    data = http_json(url.format(lat=lat, lon=lon, nm=min(max(radius_nm, 1), 250)))
    if "_error" not in data and ("ac" in data or "aircraft" in data):
        failures[p] = 0
        return data.get("ac") or data.get("aircraft") or []
    if data.get("_status") == 429:
        wait = min(max(data.get("_wait") or 15 * 60, 10), 24 * 3600)
        rest_until[p] = now + wait
        failures[p] = 0
        log(f"{name}: too many requests, leaving it alone for {wait // 60} minutes")
    else:
        log(f"no aircraft from {name}:", data.get("_error", "an answer without a list of aircraft"))
        failures[p] += 1
        if failures[p] >= 3:
            failures[p] = 0
            rest_until[p] = now + 60
            log(f"{name}: three errors in a row, leaving it alone for a minute")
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
    """Registers a BlueZ agent that gives the pairing code."""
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
            log(f"pairing: sending the code {key:06d}")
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
            log("pairing cancelled")

    bus = await MessageBus(bus_type=BusType.SYSTEM).connect()
    path = "/pocketradar/agent"
    bus.export(path, Agent())
    intro = await bus.introspect("org.bluez", "/org/bluez")
    manager = bus.get_proxy_object("org.bluez", "/org/bluez", intro).get_interface("org.bluez.AgentManager1")
    await manager.call_register_agent(path, "KeyboardDisplay")
    await manager.call_request_default_agent(path)
    return bus


def passkey_source(args):
    """Returns a coroutine that gives the six-digit code."""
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
            raise TimeoutError("no pairing code in the device's log")

        async def from_serial():
            return await asyncio.get_running_loop().run_in_executor(None, wait_for_code)
        return from_serial

    async def ask():
        return int(await asyncio.get_running_loop().run_in_executor(None, input, "code on the display: "))
    return ask


# ----------------------------------------------------------------- link ------

class Phone:
    def __init__(self, client: BleakClient, args):
        self.client = client
        self.args = args
        self.partial = b""
        self.inbox: asyncio.Queue[bytes] = asyncio.Queue()
        self.view = None
        self.greeted = False  # the device answered Hello
        self.stats = {"snapshots": 0, "aircraft": 0, "routes": 0}
        self.sender: FileSender | None = None
        self.card_info: asyncio.Queue[dict] = asyncio.Queue()
        self.downloads: asyncio.Queue[dict] = asyncio.Queue()  # how each file the device downloaded by itself ended
        self.download_logged = 0.0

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
            battery = "unknown" if msg[5] == 255 else f"{msg[5]}%"
            log(f"status: protocol {msg[1]}, firmware {msg[2]}.{msg[3]}.{msg[4]}, battery {battery}, "
                f"wifi {'yes' if msg[6] & 1 else 'no'}, map {'yes' if msg[6] & 4 else 'no'}"
                + (": the phone is not needed, the device switches Bluetooth off" if msg[6] & 128 else ""))
        elif kind == VIEW and len(msg) >= 13:
            lat, lon, radius, refresh, flags = struct.unpack_from("<iiHBB", msg, 1)
            self.view = {"lat": lat / 1e5, "lon": lon / 1e5, "radius": radius, "refresh": refresh,
                         "traffic": bool(flags & 1), "follow": bool(flags & 2)}
            log(f"view: {self.view['lat']:.4f} {self.view['lon']:.4f} radius {radius} NM, every {refresh} s, "
                f"aircraft from the phone: {'yes' if flags & 1 else 'no'}, follows the phone: {'yes' if flags & 2 else 'no'}")
            if self.view["follow"] and self.args.follow:
                await self.send_location()
        elif kind == ROUTE_REQ and len(msg) >= 9:
            callsign = msg[1:9].rstrip(b"\0").decode("ascii", "replace")
            answer = await asyncio.get_running_loop().run_in_executor(None, fetch_route, callsign)
            await self.send(answer)
            self.stats["routes"] += 1
            log(f"route {callsign}: {'found' if answer[1] else 'unknown'}")
        elif kind == CONFIG:
            log("settings: " + "; ".join(decode_config(msg[1:])))
        elif kind == FILE_STATE and (st := decode_file_state(msg)):
            if self.sender:
                self.sender.on_state(st)
            # A file the device downloads by itself says how far it is every second: a line every ten.
            quiet = st["window"] == 0 and st["status"] == RECEIVING and time.monotonic() - self.download_logged < 10
            if (st["status"] != RECEIVING or not self.sender) and not quiet:
                if st["window"] == 0:
                    self.download_logged = time.monotonic()
                name = FILE_STATUS[st["status"]] if st["status"] < len(FILE_STATUS) else st["status"]
                own = " (the device downloads it by itself)" if st["window"] == 0 else ""
                log(f"file {st['name'] or '-'}: {name}, {st['written']} of {st['size']} bytes on the card{own}")
            if st["window"] == 0 and st["status"] not in (RECEIVING, RESEND):
                self.downloads.put_nowait(st)
        elif kind == CARD_INFO and (c := decode_card_info(msg)):
            log(describe_card(c))
            self.card_info.put_nowait(c)
        else:
            log(f"unknown message {kind:#x} ({len(msg)} bytes)")

    async def send_location(self):
        lat, lon = map(float, self.args.follow)
        await self.send(struct.pack("<Bii", LOCATION, e5(lat), e5(lon)))
        log(f"location sent: {lat:.4f} {lon:.4f}")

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
                log(f"aircraft sent: {self.stats['aircraft']} in {(time.monotonic() - t0) * 1000:.0f} ms")
            await asyncio.sleep(v["refresh"])

    async def hello_loop(self):
        # Right after the first pairing the link may not be encrypted yet and the
        # device drops what is written: Hello is repeated until it answers.
        while not self.greeted:
            await self.send(struct.pack("<BBIh", HELLO, 1, int(time.time()), -time.timezone // 60))
            await asyncio.sleep(2)

    async def card_jobs(self) -> bool:
        """What the command line asks of the card, in order."""
        ok = True
        if self.args.card_do:
            action, *name = self.args.card_do
            if action not in CARD_ACTIONS or (action == "delete") != bool(name):
                log(f"--card-do: {action}? (info, cancel, format, eject, mount, install, download, delete NAME)")
                return False
            await self.send(card_ask(action, name[0] if name else ""))
            log(f"asked the card: {action}")
            if action in ("format", "eject", "mount", "delete"):  # it answers with CardInfo when done
                await asyncio.wait_for(self.card_info.get(), timeout=180)
            if action == "download":  # FileState follows each file; one without a name when there was none
                st = await asyncio.wait_for(self.downloads.get(), timeout=600)
                ok = st["status"] == DONE
                await asyncio.sleep(2)  # the card's description follows a file that took its place
        if self.args.send_file:
            path, *name = self.args.send_file
            self.sender = FileSender(self, path, name[0] if name else path.rsplit("/", 1)[-1], self.args.drop_every)
            ok = await self.sender.run()
        if self.args.card or self.args.send_file:
            while not self.card_info.empty():
                self.card_info.get_nowait()
            await self.send(card_ask("info"))
            await asyncio.wait_for(self.card_info.get(), timeout=30)
        return ok

    async def run(self):
        await self.client.start_notify(TX, self.on_packet)
        tasks = [asyncio.create_task(self.hello_loop())]
        configured = False
        jobs = None
        end = time.monotonic() + self.args.duration if self.args.duration is not None else None
        try:
            while end is None or time.monotonic() < end + 1.5:
                if self.greeted and not configured:
                    configured = True
                    cfg = config_set(self.args)
                    if cfg:
                        await self.send(cfg)
                        log("settings sent")
                    tasks.append(asyncio.create_task(self.traffic_loop()))
                    if self.args.card or self.args.card_do or self.args.send_file:
                        jobs = asyncio.create_task(self.card_jobs())
                if jobs and jobs.done():  # what was asked of the card is done: closing
                    return 0 if not jobs.exception() and jobs.result() else 1
                try:
                    msg = await asyncio.wait_for(self.inbox.get(), timeout=0.5)
                except asyncio.TimeoutError:
                    if not self.client.is_connected:
                        log("link lost")
                        return 1
                    continue
                await self.handle(msg)
        finally:
            for t in tasks:
                t.cancel()
        return 0 if self.greeted else 1


def self_test(path: str) -> int:
    """Compares this file's encoding with the vectors the firmware's code generates."""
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
    b = v["fileBegin"]
    checks["fileBegin"] = file_begin(b["name"], b["size"], int(b["crc"], 16)).hex()
    checks["fileData"] = file_data(v["fileData"]["offset"], bytes.fromhex(v["fileData"]["data"])).hex()
    checks["cardAskDelete"] = card_ask("delete", v["cardAskDelete"]["name"]).hex()
    checks["cardAskFormat"] = card_ask("format").hex()
    checks["cardAskDownload"] = card_ask("download").hex()
    failed = [name for name, got in checks.items() if got != v[name]["bytes"]]
    if f"{zlib.crc32(v['crc32']['text'].encode()):08x}" != v["crc32"]["crc"]:
        failed.append("crc32")
    for key in ("fileState", "fileStateDownload", "fileStateNoAnswer"):
        st = decode_file_state(bytes.fromhex(v[key]["bytes"]))
        if st != {k: v[key][k] for k in ("name", "size", "next", "written", "window", "status")}:
            failed.append(key)
    for key in ("cardInfo", "cardInfoUnreadable"):
        c = decode_card_info(bytes.fromhex(v[key]["bytes"]))
        if c != {k: v[key][k] for k in ("state", "sizeMb", "freeMb", "firmware", "files", "data")}:
            failed.append(key)
    lat, lon, radius, refresh, flags = struct.unpack_from("<iiHBB", bytes.fromhex(v["view"]["bytes"]), 1)
    if (lat, lon, radius, refresh, flags) != (e5(v["view"]["lat"]), e5(v["view"]["lon"]), 66, 8, 3):
        failed.append("view")
    if len(decode_config(bytes.fromhex(v["settings"]["bytes"]))) != 20:
        failed.append("settings")
    print("protocol vectors:", "all equal" if not failed else f"DIFFERENT: {failed}")
    return 1 if failed else 0


async def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--name", default="Pocket Radar")
    ap.add_argument("--address", help="Bluetooth address, to skip the search")
    ap.add_argument("--serial", help="the device's USB port, to read the pairing code")
    ap.add_argument("--passkey", type=int)
    ap.add_argument("--duration", type=float, help="seconds before disconnecting (default: until Ctrl+C)")
    ap.add_argument("--place", nargs=3, action="append", metavar=("LAT", "LON", "NAME"))
    ap.add_argument("--wifi-add", nargs=2, action="append", metavar=("NETWORK", "PASSWORD"))
    ap.add_argument("--wifi-clear", action="store_true")
    ap.add_argument("--wifi-remove", action="append", metavar="NETWORK")
    ap.add_argument("--follow", nargs=2, metavar=("LAT", "LON"))
    ap.add_argument("--set", action="append", metavar="KEY=VALUE",
                    help="brightness, timeout, refresh, units, filter, zoom, active, volume, alerts, phone, dim, off, trails, runways, relief, "
                         "lang (0 English, 1 Italian), tz")
    ap.add_argument("--no-traffic", action="store_true", help="send no aircraft, even when asked")
    ap.add_argument("--card", action="store_true", help="what is on the SD card")
    ap.add_argument("--card-do", nargs="+", metavar="ACTION", help="info, cancel, format, eject, mount, install, download, delete NAME")
    ap.add_argument("--send-file", nargs="+", metavar=("FILE", "NAME"), help="sends a file to the card's folder")
    ap.add_argument("--drop-every", type=int, default=0, metavar="N",
                    help="for tests: skips one piece in N, the first time, so that the device asks for it again")
    ap.add_argument("--self-test", metavar="VECTORS", help="checks the encoding against protocol/test-vectors.json, and exits")
    args = ap.parse_args()
    if args.self_test:
        return self_test(args.self_test)

    bus = await register_agent(passkey_source(args))
    try:
        target = args.address
        if not target:
            log("looking for the device…")
            device = await BleakScanner.find_device_by_filter(
                lambda d, ad: SERVICE in (ad.service_uuids or []) or d.name == args.name, timeout=15)
            if not device:
                log("device not found: is it on? is another phone connected to it?")
                return 2
            target = device
            log(f"found {device.name} ({device.address})")
        async with BleakClient(target, timeout=45) as client:
            backend = getattr(client, "_backend", None)
            if hasattr(backend, "_acquire_mtu"):  # BlueZ: without this, bleak always reports 23
                try:
                    await backend._acquire_mtu()
                except Exception:
                    pass
            log(f"connected, packets of {client.mtu_size} bytes")
            return await Phone(client, args).run()
    finally:
        bus.disconnect()


if __name__ == "__main__":
    try:
        sys.exit(asyncio.run(main()))
    except KeyboardInterrupt:
        sys.exit(0)
