#!/usr/bin/env python3
"""Contact sheet of the PBM boxes written by run.sh <out-dir>: python3 -I sheet.py <out-dir> <out.png> [name-prefix ...]
Each box is drawn on grey with its name under it (a 5x7 font of digits and letters is not needed: the name goes to stdout in the
order of the sheet, row by row). stdlib only."""
import sys, glob, os, zlib, struct

def read_pbm(path):
    with open(path, "rb") as f:
        data = f.read()
    parts = data.split(b"\n", 2)
    w, h = map(int, parts[1].split())
    rows = []
    stride = (w + 7) // 8
    raw = parts[2]
    for y in range(h):
        row = raw[y * stride:(y + 1) * stride]
        rows.append([(row[x // 8] >> (7 - x % 8)) & 1 for x in range(w)])
    return w, h, rows

def write_png(path, w, h, pix):
    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    raw = b"".join(b"\x00" + bytes(pix[y * w:(y + 1) * w]) for y in range(h))
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)

def main():
    out_dir, png = sys.argv[1], sys.argv[2]
    prefixes = sys.argv[3:] or [""]
    files = sorted(p for p in glob.glob(os.path.join(out_dir, "*.pbm")) if any(os.path.basename(p).startswith(x) for x in prefixes))
    boxes = [(os.path.basename(p)[:-4],) + read_pbm(p) for p in files]
    cols = 3
    gap = 12
    cellw = max(b[1] for b in boxes) + gap
    cellh = max(b[2] for b in boxes) + gap
    rows = (len(boxes) + cols - 1) // cols
    W, H = cols * cellw + gap, rows * cellh + gap
    pix = [200] * (W * H)
    for i, (name, w, h, r) in enumerate(boxes):
        ox, oy = gap + (i % cols) * cellw, gap + (i // cols) * cellh
        for y in range(h):
            for x in range(w):
                pix[(oy + y) * W + ox + x] = 0 if r[y][x] else 255
        print("%d,%d: %s" % (i // cols, i % cols, name))
    write_png(png, W, H, pix)

main()
