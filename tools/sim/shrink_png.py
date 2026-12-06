#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# dependencies = ["pillow"]
# ///
"""Makes the simulator's pictures smaller without changing a pixel.

The simulator writes uncompressed PNGs (it depends on no library): a screen
weighs 250 KB, the sheet with every screen 14 MB. They have few colours: with a
palette and compression they come down to a few KB.

    tools/sim/shrink_png.py out/screens.png

tools/dev/doc_images.py runs it on every picture it makes for docs/img.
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
        if indexed.convert("RGB").tobytes() == rgb.tobytes():  # only if it stays the same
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
        print(f"{path}: {before} -> {after} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
