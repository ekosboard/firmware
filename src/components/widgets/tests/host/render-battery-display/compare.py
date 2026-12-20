#!/usr/bin/env python3
"""compare.py <render-dir> <design-dir> <out-dir>

Compares the boxes rendered by harness.c (<name>.pbm, P4, 1 = black, the 4 px frame included) with the 1-bit images of the design
(battery_display_<name>.png, the real size of the class, drawn WITHOUT the frame). Prints one line per image and exits 0 when every
image is identical.

What is compared: a normal state, the content area (the box minus the 4 px of the frame on the right and at the bottom); the frame itself is
checked by the harness (black, 4 px). A low battery (inverse video): the whole box, which is black under the ink in both. For each image it
writes <out-dir>/<name>_cmp.png: black = ink in both, red = ink only in the design, blue = ink only in the render, white = none.
The image of the docs for the class S (docs_battery_display_S.png) is the box WITH its frame: it is compared whole.
Python 3 standard library only (a small PNG reader and writer)."""
import os
import struct
import sys
import zlib

FRAME = 4
STATES = ["", "_nodata", "_low", "_err"]
VARIANTS = ["mini", "s", "s_nov", "m", "m_nov"]


def read_png(path):
    data = open(path, "rb").read()
    pos, idat, ihdr, plte = 8, b"", None, None
    while pos < len(data):
        n, t = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if t == b"IHDR":
            ihdr = struct.unpack(">IIBBBBB", body)
        elif t == b"PLTE":
            plte = body
        elif t == b"IDAT":
            idat += body
        pos += 12 + n
    w, h, depth, ctype, _, _, interlace = ihdr
    assert interlace == 0
    ch = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
    bpp = max(1, ch * depth // 8)
    stride = (w * ch * depth + 7) // 8
    raw = zlib.decompress(idat)
    rows, prev = [], bytearray(stride)
    for y in range(h):
        f = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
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
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 255
        rows.append(line)
        prev = line
    ink = []
    for y in range(h):
        row = []
        for x in range(w):
            if depth < 8:
                v = (rows[y][x * depth // 8] >> (8 - depth - (x * depth) % 8)) & ((1 << depth) - 1)
                if ctype == 3:
                    r, g, b = plte[v * 3:v * 3 + 3]
                    lum = (r + g + b) / 3
                else:
                    lum = v * 255 / ((1 << depth) - 1)
            else:
                px = rows[y][x * ch:(x + 1) * ch]
                lum = px[0] if ctype in (0, 4) else sum(px[:3]) / 3
            row.append(1 if lum < 128 else 0)
        ink.append(row)
    return w, h, ink


def read_pbm(path):
    data = open(path, "rb").read()
    parts = data.split(b"\n", 2)
    assert parts[0] == b"P4"
    w, h = map(int, parts[1].split())
    stride = (w + 7) // 8
    body = parts[2]
    return w, h, [[(body[y * stride + x // 8] >> (7 - x % 8)) & 1 for x in range(w)] for y in range(h)]


def write_png(path, w, h, rgb_rows):
    raw = b"".join(b"\x00" + bytes(sum(r, [])) for r in rgb_rows)

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)

    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                           chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def main():
    render, design, out = sys.argv[1:4]
    os.makedirs(out, exist_ok=True)
    total = identical = 0
    for variant in VARIANTS:
        for state in STATES:
            name = variant + state
            total += 1
            try:
                dw, dh, d = read_png(os.path.join(design, "battery_display_%s.png" % name))
                mw, mh, m = read_pbm(os.path.join(render, "%s.pbm" % name))
            except FileNotFoundError as e:
                print("%-14s missing %s" % (name, e.filename))
                continue
            if (dw, dh) != (mw, mh):
                print("%-14s size differs: design %dx%d, render %dx%d" % (name, dw, dh, mw, mh))
                continue
            inverted = state == "_low"
            # content area for a normal state, the whole box under inverse video
            cw, ch = (dw, dh) if inverted else (dw - FRAME, dh - FRAME)
            only_d = only_m = 0
            rows = []
            for y in range(dh):
                row = []
                for x in range(dw):
                    inside = x < cw and y < ch
                    a, b = d[y][x], m[y][x]
                    if inside and a and not b:
                        only_d += 1
                        row.append([255, 0, 0])
                    elif inside and b and not a:
                        only_m += 1
                        row.append([0, 0, 255])
                    elif a and b:
                        row.append([0, 0, 0])
                    elif not inside:
                        row.append([200, 200, 200] if b else [255, 255, 255])    # the frame: grey, not compared
                    else:
                        row.append([255, 255, 255])
                rows.append(row)
            scale = 3
            big = [[px for px in r for _ in range(scale)] for r in rows for _ in range(scale)]
            write_png(os.path.join(out, "%s_cmp.png" % name), dw * scale, dh * scale, big)
            ok = only_d == 0 and only_m == 0
            identical += ok
            print("%-14s %dx%d  %s  (only in the design %d, only in the render %d; %s)" % (
                name, dw, dh, "IDENTICAL" if ok else "DIFFERENT", only_d, only_m,
                "whole box" if inverted else "content area, frame apart"))
    # The image of the docs for the class S is drawn WITH the frame: the whole box, frame included.
    docs = os.path.join(design, "docs_battery_display_S.png")
    if os.path.exists(docs):
        total += 1
        dw, dh, d = read_png(docs)
        mw, mh, m = read_pbm(os.path.join(render, "s.pbm"))
        diff = sum(d[y][x] != m[y][x] for y in range(min(dh, mh)) for x in range(min(dw, mw)))
        ok = (dw, dh) == (mw, mh) and diff == 0
        identical += ok
        print("%-14s %dx%d  %s  (%d pixels differ; whole box, frame included)" % ("docs_S", dw, dh, "IDENTICAL" if ok else "DIFFERENT", diff))
    print("%d of %d images identical" % (identical, total))
    return 0 if identical == total else 1


sys.exit(main())
