#!/usr/bin/env python3
"""pbm2png.py <file.pbm>...  writes <file>.png next to each P4 PBM (1 = black), 1 bit, x2 scale. zlib and struct only."""
import struct
import sys
import zlib


def chunk(kind, body):
    c = struct.pack(">I", len(body)) + kind + body
    return c + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)


def convert(path, scale=2):
    data = open(path, "rb").read()
    parts = data.split(b"\n", 2)
    assert parts[0] == b"P4"
    w, h = map(int, parts[1].split())
    bits = parts[2]
    stride = (w + 7) // 8
    rows = []
    for y in range(h):
        line = bits[y * stride:(y + 1) * stride]
        px = [(line[x // 8] >> (7 - x % 8)) & 1 for x in range(w)]       # 1 = black
        big = []
        for v in px:
            big += [v] * scale
        out = bytearray((len(big) + 7) // 8)
        for i, v in enumerate(big):
            if not v:                                                        # PNG grayscale 1 bit: 0 = black, 1 = white
                out[i // 8] |= 0x80 >> (i % 8)
        for _ in range(scale):
            rows.append(b"\x00" + bytes(out))
    raw = b"".join(rows)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w * scale, h * scale, 1, 0, 0, 0, 0)) \
        + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    open(path[:-4] + ".png", "wb").write(png)


for p in sys.argv[1:]:
    convert(p)
