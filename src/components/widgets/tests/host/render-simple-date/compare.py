#!/usr/bin/env python3
"""compare.py <render-dir> <design-dir> <out-dir> [docs-dir]

Compares the boxes rendered by harness.c (<name>.pbm, P4, 1 = black, the 4 px frame included) with the 1-bit images of the design
(simple_date_<name>.png, the real size of the class, drawn WITHOUT the frame): s, s_nodata, m, m_nodata. Prints one line per image and a
table of the differences, and exits 0 when every image is identical (the tolerance is ZERO pixels: both are LVGL 1-bit text at the same
position, nothing in the picture is approximate).

What is compared: the content area (the box minus the 4 px of the frame on the right and at the bottom); the frame itself is checked by the
harness (black, 4 px). For each image it writes <out-dir>/<name>_cmp.png: black = ink in both, red = ink only in the design, blue = ink only
in the render, white = none, grey = the frame (not compared).
Two more comparisons: the image of the docs of the design, simple_date.png (the class M WITH its frame, "Thursday 03"), is compared whole against
m.pbm; and the two widgets of ctx_simple_date.png (the design in context, 800x480, no frame) against s.pbm and m.pbm, content area, at the
places the context puts them.
With a docs-dir, the renders are written there as 1-bit PNGs at the real size, frame included: simple_date.png (250x200, "Thursday 03") and
simple_date_s.png (170x170): the images for the documentation.
Python 3 standard library only (a small PNG reader and writer)."""
import os
import struct
import sys
import zlib

FRAME = 4
NAMES = ["s", "s_nodata", "m", "m_nodata"]
# the two widgets of ctx_simple_date.png (800x480, the design in context): the box of each, in the image
CTX = {"m": (16, 16), "s": (16, 240)}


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


def write_png_1bit(path, w, h, ink):
    """Black and white, 1 bit per pixel, the real size: what the docs show."""
    rows = []
    for y in range(h):
        out = bytearray((w + 7) // 8)
        for x in range(w):
            if not ink[y][x]:                       # PNG grayscale 1 bit: 0 = black, 1 = white
                out[x // 8] |= 0x80 >> (x % 8)
        rows.append(b"\x00" + bytes(out))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)

    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 1, 0, 0, 0, 0)) +
                           chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b""))


def diff_area(d, m, x0, y0, w, h, dx=0, dy=0):
    """Pixels only in the design d and only in the render m over the w x h area at (x0, y0) of the render; d is read at (x0 + dx, y0 + dy)."""
    only_d = only_m = 0
    for y in range(y0, y0 + h):
        for x in range(x0, x0 + w):
            a, b = d[y + dy][x + dx], m[y][x]
            if a and not b:
                only_d += 1
            elif b and not a:
                only_m += 1
    return only_d, only_m


def main():
    render, design, out = sys.argv[1:4]
    docs_dir = sys.argv[4] if len(sys.argv) > 4 else None
    os.makedirs(out, exist_ok=True)
    total = identical = 0
    renders = {}
    print("%-12s %-8s %-8s %s" % ("image", "size", "result", "pixels only in the design / only in the render (content area, frame apart)"))
    for name in NAMES:
        total += 1
        try:
            dw, dh, d = read_png(os.path.join(design, "simple_date_%s.png" % name))
            mw, mh, m = read_pbm(os.path.join(render, "%s.pbm" % name))
        except FileNotFoundError as e:
            print("%-12s missing %s" % (name, e.filename))
            continue
        renders[name] = (mw, mh, m)
        if (dw, dh) != (mw, mh):
            print("%-12s size differs: design %dx%d, render %dx%d" % (name, dw, dh, mw, mh))
            continue
        cw, ch = dw - FRAME, dh - FRAME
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
        print("%-12s %dx%-4d %-9s %d / %d" % (name, dw, dh, "IDENTICAL" if ok else "DIFFERENT", only_d, only_m))

    # The image of the docs of the design is the class M WITH its frame: the whole box.
    docs = os.path.join(design, "simple_date.png")
    if os.path.exists(docs) and "m" in renders:
        total += 1
        dw, dh, d = read_png(docs)
        mw, mh, m = renders["m"]
        only_d, only_m = diff_area(d, m, 0, 0, min(dw, mw), min(dh, mh))
        ok = (dw, dh) == (mw, mh) and only_d == 0 and only_m == 0
        identical += ok
        print("%-12s %dx%-4d %-9s %d / %d  (whole box, frame included)" % ("docs_m", dw, dh, "IDENTICAL" if ok else "DIFFERENT", only_d, only_m))

    # The design in context: the two widgets at their places on the 800x480 screen, content area, no frame in the image.
    ctx = os.path.join(design, "ctx_simple_date.png")
    if os.path.exists(ctx):
        cw_, ch_, c = read_png(ctx)
        for name in ("m", "s"):
            if name not in renders:
                continue
            total += 1
            mw, mh, m = renders[name]
            x0, y0 = CTX[name]
            only_d, only_m = diff_area(c, m, 0, 0, mw - FRAME, mh - FRAME, x0, y0)
            ok = only_d == 0 and only_m == 0
            identical += ok
            print("%-12s %dx%-4d %-9s %d / %d  (at %d,%d of ctx_simple_date.png, content area)" % (
                "ctx_" + name, mw, mh, "IDENTICAL" if ok else "DIFFERENT", only_d, only_m, x0, y0))

    if docs_dir and "m" in renders and "s" in renders:
        os.makedirs(docs_dir, exist_ok=True)
        for name, fname in (("m", "simple_date.png"), ("s", "simple_date_s.png")):
            w, h, ink = renders[name]
            write_png_1bit(os.path.join(docs_dir, fname), w, h, ink)
            print("docs image written: %s (%dx%d, 1 bit, frame included)" % (os.path.join(docs_dir, fname), w, h))
    print("%d of %d images identical" % (identical, total))
    return 0 if identical == total else 1


sys.exit(main())
