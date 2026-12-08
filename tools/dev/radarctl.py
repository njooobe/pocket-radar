#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# dependencies = ["pyserial", "pillow"]
# ///
"""Talks to the Pocket Radar over its USB port.

  radarctl.py status                     any console command (help lists them)
  radarctl.py key r r o                  presses keys
  radarctl.py shot screen.png            saves what the display shows
  radarctl.py wifi-from-env ../../wifi.env   saves the network written in a WIFI_SSID=/WIFI_PASS= file
  radarctl.py log 10                     shows the log for ten seconds
  radarctl.py sd put file [name]         sends a file to the SD card, over Wi-Fi (the computer's network)
  radarctl.py sd fetch url name [crc32]  the device downloads a file into the card's folder (a release's map)
  radarctl.py sd test [KB]               writes that much (4096) to the card, reads it back and compares

Options: --port /dev/ttyACM0, --scale 3 (enlargement of the screenshot), --verbose.
"""
import argparse
import base64
import sys
import time

import serial

VERBOSE = False


def open_port(port: str) -> serial.Serial:
    # DTR and RTS stay as the system sets them (both active): on the ESP32-S3's
    # USB port it is "DTR off, RTS on" that restarts the board.
    s = serial.Serial(port, 115200, timeout=0.2)
    # When the board appears on USB the system may write to it to find out what
    # it is (ModemManager sends AT commands): those characters would wait in the
    # line and spoil the first command. An empty line makes the firmware drop
    # them; its answer does not matter.
    s.write(b"\n")
    time.sleep(0.15)
    s.reset_input_buffer()
    return s


def is_log(line: str) -> bool:
    return len(line) > 3 and line[0] in "IWEDV" and line[1:3] == " ("


def command(s: serial.Serial, line: str, timeout: float = 15.0) -> list[str]:
    """Sends a command and returns the lines of the answer (log lines included with --verbose)."""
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
    raise TimeoutError(f"no answer to '{line}': is the firmware running?")


def screenshot(s: serial.Serial, path: str, scale: int) -> None:
    from PIL import Image

    lines = command(s, "shot", timeout=30)
    begin = next((i for i, l in enumerate(lines) if l.startswith("#SHOT BEGIN")), None)
    end = next((i for i, l in enumerate(lines) if l.startswith("#SHOT END")), None)
    if begin is None or end is None:
        raise RuntimeError("incomplete screenshot")
    _, _, w, h, _fmt = lines[begin].split()
    w, h = int(w), int(h)
    data = base64.b64decode("".join(l[1:] for l in lines[begin + 1:end] if l.startswith("#")))
    if len(data) != w * h * 2:
        raise RuntimeError(f"expected {w * h * 2} bytes, got {len(data)}")
    img = Image.new("RGB", (w, h))
    px = img.load()
    for i in range(w * h):
        v = data[2 * i] | (data[2 * i + 1] << 8)
        r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
        px[i % w, i // w] = ((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2))
    if scale > 1:
        img = img.resize((w * scale, h * scale), Image.NEAREST)
    img.save(path)
    print(f"saved {path} ({w}x{h}, x{scale})")


def put_file(s: serial.Serial, path: str, name: str | None) -> bool:
    """Sends a file to the device's SD card over Wi-Fi.

    The computer serves it for a moment on the home network and tells the
    device, over USB, where to fetch it. Computer and device must be on the
    same network.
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
    m = re.search(r"wifi\s+connected .*?(\d+\.\d+\.\d+\.\d+)", status)
    if not m:
        print("the device is not on Wi-Fi: the file goes that way")
        return False
    device_ip = m.group(1)
    # The address this computer has on the device's network.
    probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    probe.connect((device_ip, 9))
    my_ip = probe.getsockname()[0]
    probe.close()

    token = secrets.token_urlsafe(12)  # only who knows the whole address gets the file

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
    print(f"{name}: {size / 1e6:.1f} MB to {device_ip}")
    try:
        return fetch(s, f"sd fetch {url} {name} {crc:08x}", size)
    finally:
        server.shutdown()


def fetch(s: serial.Serial, line: str, size: int = 0) -> bool:
    """Sends an "sd fetch" line and follows the download until the device has finished."""
    s.reset_input_buffer()
    s.write((line + "\n").encode())
    ok, buf, last = False, b"", time.monotonic()
    while time.monotonic() - last < 60:  # a minute without news: something has stopped
        buf += s.read(4096)
        while b"\n" in buf:
            raw, buf = buf.split(b"\n", 1)
            text = raw.decode("utf-8", "replace").rstrip("\r")
            last = time.monotonic()
            if text == "#DONE":
                return ok
            if text.startswith("#PROGRESS"):
                done = int(text.split()[1])
                share = f"  {100 * done // size:3d}%" if size else ""
                sys.stdout.write(f"\r  {done / 1e6:6.1f} MB{share}")
                sys.stdout.flush()
            elif text == "ok":
                ok = True
            elif text and (not is_log(text) or VERBOSE):
                print("\r" + text)
    print("\nno news from the device for a minute")
    return False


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
    ap.add_argument("--verbose", action="store_true", help="also show the log lines")
    ap.add_argument("words", nargs="+")
    args = ap.parse_args()
    global VERBOSE
    VERBOSE = args.verbose
    s = open_port(args.port)
    try:
        verb = args.words[0]
        if verb == "shot":
            screenshot(s, args.words[1] if len(args.words) > 1 else "screen.png", args.scale)
        elif verb == "wifi-from-env":
            env = read_env(args.words[1])
            ssid, password = env["WIFI_SSID"], env.get("WIFI_PASS", "")
            lines = command(s, f'wifi add "{ssid}" "{password}"')
            print("\n".join(l for l in lines if not l.startswith("#")))
        elif verb == "sd" and len(args.words) >= 3 and args.words[1] == "put":
            return 0 if put_file(s, args.words[2], args.words[3] if len(args.words) > 3 else None) else 1
        elif verb == "sd" and len(args.words) >= 4 and args.words[1] == "fetch":
            return 0 if fetch(s, " ".join(args.words)) else 1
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
            patience = 15.0
            if args.words[:2] == ["sd", "test"]:
                # Writing and reading back: a slow card does 100 KB a second.
                kb = int(args.words[2]) if len(args.words) > 2 and args.words[2].isdigit() else 4096
                patience = 30 + kb / 50
            print("\n".join(command(s, line, patience)))
    finally:
        s.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
