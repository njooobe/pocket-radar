#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# dependencies = ["pillow"]
# ///
"""Rimpicciolisce le immagini del simulatore senza cambiarne un pixel.

Il simulatore scrive PNG non compressi (non dipende da nessuna libreria): una
schermata pesa 250 KB, il foglio con tutte le schermate 14 MB. Hanno pochi
colori: con una tavolozza e la compressione scendono a pochi KB.

    tools/sim/shrink_png.py docs/img/lcd-*.png docs/img/schermate.png
"""
import os
import sys

from PIL import Image


def shrink(path: str) -> tuple[int, int]:
    before = os.path.getsize(path)
    rgb = Image.open(path).convert("RGB")
    colors = rgb.getcolors(maxcolors=256)
    out = rgb
    if colors:
        indexed = rgb.quantize(colors=len(colors), method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
        if indexed.convert("RGB").tobytes() == rgb.tobytes():  # solo se resta identica
            out = indexed
    tmp = path + ".tmp"
    out.save(tmp, format="PNG", optimize=True)
    if os.path.getsize(tmp) < before:
        os.replace(tmp, path)
    else:
        os.remove(tmp)
    return before, os.path.getsize(path)


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    for path in sys.argv[1:]:
        before, after = shrink(path)
        print(f"{path}: {before} -> {after} byte")
    return 0


if __name__ == "__main__":
    sys.exit(main())
