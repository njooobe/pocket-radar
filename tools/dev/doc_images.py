#!/usr/bin/env python3
"""Makes the pictures in docs/img, in English (NAME.png) and Italian (NAME.it.png).

    tools/dev/doc_images.py

The device's screens come from the simulator, so it needs:
  - the simulator:   cmake -S tools/sim -B build && cmake --build build
  - the two maps:    uv run tools/basemap/build_basemap.py (and again with --card)
  - the aircraft tables:  python3 tools/aircraft/build_aircraft.py
  - the relief:      uv run tools/relief/build_relief.py
The app's screens are the ones its tests draw (cd android && ./gradlew
testDebugUnitTest): they are copied from android/app/build/screens.
"""
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SIM = ROOT / "build" / "pr_sim"
MAP = ROOT / "out" / "basemap.prmap"
CARD_MAP = ROOT / "out" / "basemap-card.prmap"
AIRCRAFT = ROOT / "out" / "aircraft.prair"
RELIEF = ROOT / "out" / "relief.prrel"
TRAFFIC = ROOT / "tools" / "sim" / "samples" / "rome.json"
APP_SCREENS = ROOT / "android" / "app" / "build" / "screens"
IMG = ROOT / "docs" / "img"
LANGUAGES = ["en", "it"]

# The device's pictures: file name, the simulator's scene, and whether the
# view is drawn from the map for the card.
DEVICE = [
    ("lcd-map", "zoom2", False),
    ("lcd-map-wide", "zoom0", False),
    ("lcd-selection", "select", False),
    ("lcd-detail", "detail", False),
    ("lcd-route", "route", False),
    ("lcd-aircraft", "aircraft", False),
    ("lcd-menu", "menu", False),
    ("lcd-look", "look-runways", True),
    ("lcd-move", "move", False),
    ("lcd-info", "info", False),
    ("lcd-sd-card", "card", True),
    ("lcd-map-card", "zoom4", True),
    ("lcd-airport", "airport", True),
    ("lcd-relief", "relief", True),
    ("lcd-emergency", "emergency", False),
    ("lcd-code", "pairing", False),
    ("lcd-no-link", "nolink", False),
]
# The app's pictures the docs show.
APP = ["app-home", "app-first-start", "app-resting", "app-display", "app-map", "app-sound", "app-card"]


def file_name(base: str, language: str) -> str:
    return f"{base}.png" if language == "en" else f"{base}.{language}.png"


def main() -> int:
    for need in (SIM, MAP, CARD_MAP, AIRCRAFT, RELIEF, TRAFFIC):
        if not need.exists():
            print(f"missing {need.relative_to(ROOT)}: see the notes at the top of this script")
            return 1
    made = []
    for language in LANGUAGES:
        for base, scene, card in DEVICE:
            out = IMG / file_name(base, language)
            # The card's map comes with the card's relief; the built-in one is shown as a device without a card has it.
            args = [SIM, "--map", CARD_MAP if card else MAP, "--aircraft", AIRCRAFT, "--traffic", TRAFFIC, "--scene", scene,
                    "--lang", language, "--scale", "2", "--out", out] + (["--card", "--relief", RELIEF] if card else [])
            subprocess.run([str(a) for a in args], check=True, capture_output=True)
            made.append(out)
        sheet = IMG / file_name("screens", language)
        subprocess.run([str(a) for a in (SIM, "--map", MAP, "--aircraft", AIRCRAFT, "--traffic", TRAFFIC, "--lang", language,
                                         "--sheet", sheet)], check=True, capture_output=True)
        made.append(sheet)
        for base in APP:
            src = APP_SCREENS / file_name(base, language)
            if not src.exists():
                print(f"missing {src.relative_to(ROOT)}: run the app's tests first")
                return 1
            shutil.copyfile(src, IMG / src.name)
            made.append(IMG / src.name)
    # The simulator writes uncompressed pictures: a palette brings them down to a few KB.
    subprocess.run([str(ROOT / "tools" / "sim" / "shrink_png.py"), *map(str, made)], check=True,
                   stdout=subprocess.DEVNULL)
    print(f"{len(made)} pictures in {IMG.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
