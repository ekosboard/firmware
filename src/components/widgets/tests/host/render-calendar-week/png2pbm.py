#!/usr/bin/env python3
"""png2pbm.py <out-dir> <file.png>...  writes <out-dir>/<name>.pbm (P4, 1 = black) for each 1-bit grayscale PNG (the design images).
zlib and struct only: no imaging library needed."""
import os
import struct
import sys
import zlib


def decode(path):
    data = open(path, "rb").read()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", path
    pos, idat, hdr = 8, b"", None
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            hdr = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat += body
        pos += 12 + n
    w, h, depth, ctype, _, _, interlace = hdr
    assert depth == 1 and ctype == 0 and interlace == 0, "%s: only 1-bit grayscale PNG (%r)" % (path, hdr)
    stride = (w + 7) // 8
    raw = zlib.decompress(idat)
    rows, prev = [], bytearray(stride)
    p = 0
    for _ in range(h):
        f = raw[p]
        line = bytearray(raw[p + 1:p + 1 + stride])
        p += 1 + stride
        bpp = 1
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if f == 1:
                line[i] = (line[i] + a) & 255
            elif f == 2:
                line[i] = (line[i] + b) & 255
            elif f == 3:
                line[i] = (line[i] + ((a + b) >> 1)) & 255
            elif f == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                pr = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 255
        rows.append(bytes(line))
        prev = line
    return w, h, rows


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    for path in sys.argv[2:]:
        w, h, rows = decode(path)
        name = os.path.splitext(os.path.basename(path))[0]
        with open(os.path.join(out, name + ".pbm"), "wb") as f:
            f.write(b"P4\n%d %d\n" % (w, h))
            for row in rows:
                f.write(bytes((~b) & 255 for b in row))      # PNG: 1 = white; PBM: 1 = black
    return 0


if __name__ == "__main__":
    sys.exit(main())
