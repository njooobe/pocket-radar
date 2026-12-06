#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# dependencies = ["pyserial", "pillow"]
# ///
"""Parla con il Pocket Radar attraverso la porta USB.

  radarctl.py status                     un comando qualsiasi della console
  radarctl.py key r r o                  preme i tasti
  radarctl.py shot schermo.png           salva quello che c'è sul display
  radarctl.py wifi-from-env ../../wifi.env   salva la rete scritta in un file WIFI_SSID=/WIFI_PASS=
  radarctl.py log 10                     mostra il log per dieci secondi
  radarctl.py sd put file [nome]         manda un file alla scheda SD, via Wi-Fi (stessa rete del computer)

Opzioni: --port /dev/ttyACM0, --scale 3 (ingrandimento dello screenshot), --verbose.
"""
import argparse
import base64
import sys
import time

import serial

VERBOSE = False


def open_port(port: str) -> serial.Serial:
    # DTR e RTS restano come li mette il sistema (entrambi attivi): sulla porta
    # USB dell'ESP32-S3 è la combinazione "DTR spento, RTS acceso" che riavvia la scheda.
    s = serial.Serial(port, 115200, timeout=0.2)
    # Quando la scheda compare sulla USB, il sistema può scriverle qualcosa per
    # capire che dispositivo è (ModemManager manda comandi AT): quei caratteri
    # restano nella riga in attesa e rovinerebbero il primo comando. Una riga
    # vuota li fa scartare al firmware; la sua risposta non interessa.
    s.write(b"\n")
    time.sleep(0.15)
    s.reset_input_buffer()
    return s


def is_log(line: str) -> bool:
    return len(line) > 3 and line[0] in "IWEDV" and line[1:3] == " ("


def command(s: serial.Serial, line: str, timeout: float = 15.0) -> list[str]:
    """Invia un comando e restituisce le righe della risposta (log compreso)."""
    s.reset_input_buffer()
    s.write((line + "\n").encode())
    out, deadline, buf = [], time.monotonic() + timeout, b""
    while time.monotonic() < deadline:
        buf += s.read(4096)
        while b"\n" in buf:
            raw, buf = buf.split(b"\n", 1)
            text = raw.decode("utf-8", "replace").rstrip("\r")
            if text == "#DONE":
                return out
            if not is_log(text) or VERBOSE:
                out.append(text)
    raise TimeoutError(f"nessuna risposta a '{line}': il firmware è in esecuzione?")


def screenshot(s: serial.Serial, path: str, scale: int) -> None:
    from PIL import Image

    lines = command(s, "shot", timeout=30)
    begin = next((i for i, l in enumerate(lines) if l.startswith("#SHOT BEGIN")), None)
    end = next((i for i, l in enumerate(lines) if l.startswith("#SHOT END")), None)
    if begin is None or end is None:
        raise RuntimeError("screenshot incompleto")
    _, _, w, h, _fmt = lines[begin].split()
    w, h = int(w), int(h)
    data = base64.b64decode("".join(l[1:] for l in lines[begin + 1:end] if l.startswith("#")))
    if len(data) != w * h * 2:
        raise RuntimeError(f"attesi {w * h * 2} byte, ricevuti {len(data)}")
    img = Image.new("RGB", (w, h))
    px = img.load()
    for i in range(w * h):
        v = data[2 * i] | (data[2 * i + 1] << 8)
        r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
        px[i % w, i // w] = ((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2))
    if scale > 1:
        img = img.resize((w * scale, h * scale), Image.NEAREST)
    img.save(path)
    print(f"salvato {path} ({w}x{h}, x{scale})")


def put_file(s: serial.Serial, path: str, name: str | None) -> bool:
    """Manda un file alla scheda SD del dispositivo attraverso il Wi-Fi.

    Il computer lo serve per un momento sulla rete di casa e dice al
    dispositivo, sulla USB, dove andarlo a prendere. Computer e dispositivo
    devono essere sulla stessa rete.
    """
    import http.server
    import os
    import re
    import secrets
    import socket
    import threading
    import zlib

    name = name or os.path.basename(path)
    size = os.path.getsize(path)
    crc = 0
    with open(path, "rb") as f:
        while chunk := f.read(1 << 20):
            crc = zlib.crc32(chunk, crc)

    status = "\n".join(command(s, "status"))
    m = re.search(r"wifi\s+connesso .*?(\d+\.\d+\.\d+\.\d+)", status)
    if not m:
        print("il dispositivo non è collegato al Wi-Fi: il file passa da lì")
        return False
    device_ip = m.group(1)
    # L'indirizzo con cui questo computer si presenta sulla rete del dispositivo.
    probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    probe.connect((device_ip, 9))
    my_ip = probe.getsockname()[0]
    probe.close()

    token = secrets.token_urlsafe(12)  # solo chi conosce l'indirizzo completo riceve il file

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path != f"/{token}/{name}" or self.client_address[0] != device_ip:
                self.send_error(404)
                return
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Length", str(size))
            self.end_headers()
            with open(path, "rb") as f:
                while chunk := f.read(1 << 16):
                    self.wfile.write(chunk)

        def log_message(self, *a):
            pass

    server = http.server.ThreadingHTTPServer((my_ip, 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    url = f"http://{my_ip}:{server.server_address[1]}/{token}/{name}"
    print(f"{name}: {size / 1e6:.1f} MB verso {device_ip}")
    s.reset_input_buffer()
    s.write(f"sd fetch {url} {name} {crc:08x}\n".encode())
    ok, buf, last = False, b"", time.monotonic()
    try:
        while time.monotonic() - last < 60:  # un minuto senza notizie: qualcosa si è fermato
            buf += s.read(4096)
            while b"\n" in buf:
                raw, buf = buf.split(b"\n", 1)
                text = raw.decode("utf-8", "replace").rstrip("\r")
                last = time.monotonic()
                if text == "#DONE":
                    return ok
                if text.startswith("#PROGRESS"):
                    done = int(text.split()[1])
                    sys.stdout.write(f"\r  {done / 1e6:6.1f} MB  {100 * done // max(size, 1):3d}%")
                    sys.stdout.flush()
                elif text == "ok":
                    ok = True
                elif text and (not is_log(text) or VERBOSE):
                    print("\r" + text)
        print("\nnessuna notizia dal dispositivo da un minuto")
        return False
    finally:
        server.shutdown()


def read_env(path: str) -> dict[str, str]:
    values = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line and not line.startswith("#") and "=" in line:
                k, v = line.split("=", 1)
                values[k.strip()] = v.strip().strip('"')
    return values


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", default="/dev/ttyACM0")
    ap.add_argument("--scale", type=int, default=3)
    ap.add_argument("--verbose", action="store_true", help="mostra anche le righe di log")
    ap.add_argument("words", nargs="+")
    args = ap.parse_args()
    global VERBOSE
    VERBOSE = args.verbose
    s = open_port(args.port)
    try:
        verb = args.words[0]
        if verb == "shot":
            screenshot(s, args.words[1] if len(args.words) > 1 else "schermo.png", args.scale)
        elif verb == "wifi-from-env":
            env = read_env(args.words[1])
            ssid, password = env["WIFI_SSID"], env.get("WIFI_PASS", "")
            lines = command(s, f'wifi add "{ssid}" "{password}"')
            print("\n".join(l for l in lines if not l.startswith("#")))
        elif verb == "sd" and len(args.words) >= 3 and args.words[1] == "put":
            return 0 if put_file(s, args.words[2], args.words[3] if len(args.words) > 3 else None) else 1
        elif verb == "log":
            end = time.monotonic() + float(args.words[1] if len(args.words) > 1 else 10)
            while time.monotonic() < end:
                chunk = s.read(4096)
                if chunk:
                    sys.stdout.write(chunk.decode("utf-8", "replace"))
                    sys.stdout.flush()
        elif verb == "key":
            # One word for all the keys: the device takes at most eight words in a line.
            print("\n".join(command(s, "key " + "".join(args.words[1:]))))
        else:
            # The device splits on spaces: quote the words that contain one.
            line = " ".join(f'"{w}"' if (" " in w or not w) else w for w in args.words)
            print("\n".join(command(s, line)))
    finally:
        s.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
