#!/usr/bin/env python3
"""Turns Silkscreen (OFL) into the bitmap tables the firmware draws with.

Usage:  uv run --with pillow tools/fontgen/fontgen.py
Writes firmware/components/core/src/font_data.cpp

Silkscreen is drawn on an 8 px grid: at that size each pixel of the font is a
pixel of the display, so the conversion is exact. The font is "unicase" (small
letters are capitals): the table holds only the capitals, and the firmware
converts the text before drawing it.
"""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

HERE = Path(__file__).resolve().parent
OUT = HERE.parents[1] / "firmware" / "components" / "core" / "src" / "font_data.cpp"

SIZE = 8
ROWS = 10          # 3 rows for accents, 5 for capitals, 2 below the baseline
TOP = 1            # the row of the image that is row 0 of the glyph
ASCII = [chr(c) for c in range(32, 97)] + list("{|}~")   # 32..96 and 123..126
EXTRA = "°©ÀÈÉÌÒÙ"


def glyph(font, ch):
    im = Image.new("1", (20, 16), 0)
    d = ImageDraw.Draw(im)
    d.fontmode = "1"
    d.text((0, 0), ch, font=font, fill=1)
    adv = int(round(font.getlength(ch)))
    rows = []
    for r in range(ROWS):
        bits = 0
        for x in range(16):
            if im.getpixel((x, TOP + r)):
                bits |= 0x8000 >> x
        rows.append(bits)
    # no pixel may fall outside the cell
    for y in range(16):
        for x in range(20):
            if im.getpixel((x, y)):
                assert TOP <= y < TOP + ROWS and x < 16, (ch, x, y)
    return adv, rows


def table(name, font, chars):
    lines = [f"static const Glyph {name}[] = {{"]
    for ch in chars:
        adv, rows = glyph(font, ch)
        label = ch if ch not in "\\" else "backslash"
        lines.append("    {%d, {%s}},  // %s" % (adv, ", ".join("0x%04X" % r for r in rows), label))
    lines.append("};")
    return "\n".join(lines)


def main():
    out = [
        "// Made by tools/fontgen/fontgen.py: do not edit by hand.",
        "// Font: Silkscreen, (c) The Silkscreen Project Authors, SIL Open Font License 1.1.",
        '#include "pr/font.h"',
        "",
        "namespace pr {",
        "",
        "static const uint16_t kExtraCodes[] = {%s};" % ", ".join("0x%04X" % ord(c) for c in EXTRA),
        "",
    ]
    for var, file in (("Regular", "Silkscreen-Regular.ttf"), ("Bold", "Silkscreen-Bold.ttf")):
        font = ImageFont.truetype(str(HERE / file), SIZE)
        out.append(table(f"k{var}Ascii", font, ASCII))
        out.append("")
        out.append(table(f"k{var}Extra", font, EXTRA))
        out.append("")
        out.append(
            f"const Font kFont{var} = {{k{var}Ascii, k{var}Extra, kExtraCodes, {len(EXTRA)}}};"
        )
        out.append("")
    out.append("}  // namespace pr")
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text("\n".join(out) + "\n", encoding="utf-8")
    print(f"wrote {OUT} ({len(ASCII)} + {len(EXTRA)} glyphs per font)")


if __name__ == "__main__":
    main()
