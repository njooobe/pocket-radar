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
        elif verb == "log":
            end = time.monotonic() + float(args.words[1] if len(args.words) > 1 else 10)
            while time.monotonic() < end:
                chunk = s.read(4096)
                if chunk:
                    sys.stdout.write(chunk.decode("utf-8", "replace"))
                    sys.stdout.flush()
        else:
            # The device splits on spaces: quote the words that contain one.
            line = " ".join(f'"{w}"' if (" " in w or not w) else w for w in args.words)
            print("\n".join(command(s, line)))
    finally:
        s.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
