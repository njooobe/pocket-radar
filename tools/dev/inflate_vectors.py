#!/usr/bin/env python3
"""Writes firmware/components/core/tests/inflate_vectors.h: deflate streams made
by zlib, for the tests of the core's inflater to open. What each inflates to
is made again by the tests themselves, from the same rules as here.

  tools/dev/inflate_vectors.py

Run again only to add a stream: the header is in the repository.
"""
import zlib
from pathlib import Path

OUT = Path(__file__).resolve().parents[2] / "firmware" / "components" / "core" / "tests" / "inflate_vectors.h"
PHRASE = b"the shape of the land, "


def text(n: int) -> bytes:
    """Words that come back at many distances: plenty for a stream to point back to."""
    return bytes(PHRASE[i % len(PHRASE)] ^ ((i // 97) & 3) for i in range(n))


def skewed() -> bytes:
    """4095 bytes with the value k 2048 >> k times, shuffled: codes from 1 to 12 bits long."""
    data = bytearray()
    for k in range(12):
        data += bytes([k]) * (2048 >> k)
    r = 2022
    for i in range(len(data) - 1, 0, -1):
        r = (r * 1103515245 + 12345) & 0xFFFFFFFF
        j = (r >> 8) % (i + 1)
        data[i], data[j] = data[j], data[i]
    return bytes(data)


def deflate(data: bytes, level: int = 9, strategy: int = zlib.Z_DEFAULT_STRATEGY) -> bytes:
    c = zlib.compressobj(level, zlib.DEFLATED, -15, 8, strategy)
    return c.compress(data) + c.flush()


def mixed() -> bytes:
    """Blocks of every kind one after the other, with the empty stored block of a flush after each:
    a stored block starts at a whole byte, wherever the bits before it ended."""
    c = zlib.compressobj(9, zlib.DEFLATED, -15)
    out = c.compress(text(500)) + c.flush(zlib.Z_FULL_FLUSH)
    out += c.compress(skewed()[:1500]) + c.flush(zlib.Z_SYNC_FLUSH)
    rest = text(900)[500:]
    for i in range(0, len(rest), 25):
        out += c.compress(rest[i:i + 25]) + c.flush(zlib.Z_SYNC_FLUSH)
    return out + c.flush()


def runs() -> bytes:
    """Run k: the letter 65 + k % 7, 20000 + 1111 * k times."""
    return b"".join(bytes([65 + k % 7]) * (20000 + 1111 * k) for k in range(8))


def flushed_runs() -> bytes:
    """Each run a block of its own, with a flush after it. A long run makes a block of three or
    four words, each of a bit or two: whoever reads bits ahead has read past the end of such a
    block when the stored block of the flush begins, and must go back."""
    c = zlib.compressobj(9, zlib.DEFLATED, -15)
    out = b""
    for k in range(8):
        out += c.compress(bytes([65 + k % 7]) * (20000 + 1111 * k)) + c.flush(zlib.Z_FULL_FLUSH)
    return out + c.flush()


STREAMS = [
    ("Stored", "text(300), not compressed", deflate(text(300), 0)),
    ("Fixed", "text(600), with the code the format fixes", deflate(text(600), 9, zlib.Z_FIXED)),
    ("Dynamic", "skewed(), with a code of its own whose longest words are longer than nine bits", deflate(skewed())),
    ("Mixed", "text(500), the first 1500 of skewed(), the rest of text(900): blocks of every kind", mixed()),
    ("Runs", "runs(), a block and a flush for each run", flushed_runs()),
    ("Empty", "nothing", deflate(b"")),
]


def main() -> None:
    lines = ["// Deflate streams made by zlib, for testInflate. Written by tools/dev/inflate_vectors.py,",
             "// which says what each inflates to.", "#pragma once", "", "#include <cstdint>", ""]
    for name, what, data in STREAMS:
        lines.append(f"// {what}: {len(data)} bytes")
        lines.append(f"static const uint8_t kDeflated{name}[] = {{")
        for i in range(0, len(data), 24):
            lines.append("    " + ", ".join(f"0x{b:02x}" for b in data[i:i + 24]) + ",")
        lines.append("};")
        lines.append("")
    OUT.write_text("\n".join(lines))
    print(f"{OUT.name}: {', '.join(f'{name} {len(data)}' for name, _, data in STREAMS)}")


if __name__ == "__main__":
    main()
