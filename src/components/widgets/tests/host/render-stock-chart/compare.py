#!/usr/bin/env python3
"""compare.py <render-dir> <design-dir> <out-dir>

Compares the boxes rendered by harness.c (<name>.pbm, P4, 1 = black, the 4 px frame included) with the 1-bit images of the design
(stock_chart_<name>.png, the real size of the class, drawn WITHOUT the frame): s, s_down, s_flat, s_nodata, m, m_down, m_flat, m_nodata.
Prints one line per image and exits 0 when every image passes. For each image it writes <out-dir>/<name>_cmp.png: black = ink in both,
red = ink only in the design, blue = ink only in the render, grey = the frame (not compared), white = none.

What is compared, in three parts of the content area (the box minus the 4 px of the frame on the right and at the bottom):
  1. everything above the curve (symbol, "1D", variation, price, arrow): pixel for pixel;
  2. the rule (the last two rows of the chart box) and the hatching: the rule pixel for pixel, the hatching by its columns (the same x, the
     same bottom row, and the top of each column within TOL of the design line);
  3. the line of the curve: the design's curve is not the output of LVGL's rasteriser (it was drawn with another one and no list of prices
     comes with it, see fit_series.py), so the line is compared by the top row of its ink in every column: the largest and the mean gap.
An image passes when 1 and 2 are exact and 3 stays within TOL = 2 rows in every column. The two rasterisers place the 2 px line of a segment
on the same rows or one row off almost everywhere (the line says how many columns); the few columns at 2 rows are steep segments, where
the end points are rounded differently. The no-data images have no curve and are compared whole, pixel for pixel.
Python 3 standard library only (a small PNG reader and writer)."""
import os
import struct
import sys
import zlib

FRAME = 4
TOL = 2
NAMES = ["s", "s_down", "s_flat", "s_nodata", "m", "m_down", "m_flat", "m_nodata"]
# the chart of each class: x, y, w, box h (the rule is the last 2 rows of the box, the curve is above it)
CHART = {"s": (16, 80, 268, 44), "m": (16, 104, 368, 80)}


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


def column_top(img, x, y0, y1):
    for y in range(y0, y1):
        if img[y][x]:
            return y
    return None


def main():
    render, design, out = sys.argv[1:4]
    os.makedirs(out, exist_ok=True)
    total = passed = exact = 0
    for name in NAMES:
        total += 1
        try:
            dw, dh, d = read_png(os.path.join(design, "stock_chart_%s.png" % name))
            mw, mh, m = read_pbm(os.path.join(render, "%s.pbm" % name))
        except FileNotFoundError as e:
            print("%-10s missing %s" % (name, e.filename))
            continue
        if (dw, dh) != (mw, mh):
            print("%-10s size differs: design %dx%d, render %dx%d" % (name, dw, dh, mw, mh))
            continue
        cw, ch = dw - FRAME, dh - FRAME                 # the content area
        cx, cy, cwid, cbox = CHART[name[0]]
        base_y = cy + cbox - 2
        nodata = name.endswith("_nodata")
        only_d = [0, 0, 0]                              # above the curve, the curve area, the rule
        only_m = [0, 0, 0]
        rows = []
        for y in range(dh):
            row = []
            part = 0 if y < cy else (1 if y < base_y else 2)
            for x in range(dw):
                inside = x < cw and y < ch
                a, b = d[y][x], m[y][x]
                if inside and a and not b:
                    only_d[part] += 1
                    row.append([255, 0, 0])
                elif inside and b and not a:
                    only_m[part] += 1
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

        head_ok = only_d[0] == 0 and only_m[0] == 0
        rule_ok = only_d[2] == 0 and only_m[2] == 0
        if nodata:
            ok = head_ok and rule_ok and only_d[1] == 0 and only_m[1] == 0
            exact += ok
            passed += ok
            print("%-10s %dx%d  %s  (whole content area: %d pixels only in the design, %d only in the render)" % (
                name, dw, dh, "IDENTICAL" if ok else "DIFFERENT", sum(only_d), sum(only_m)))
            continue
        # the hatching columns and the line: the top row of the ink of every column of the chart, above the rule
        gaps, hatch_bad = [], 0
        for dx in range(cwid):
            x = cx + dx
            td, tm = column_top(d, x, cy, base_y), column_top(m, x, cy, base_y)
            if td is None or tm is None:
                gaps.append(99)
                continue
            gaps.append(abs(td - tm))
            if dx % 4 == 0:             # a hatching column: black from the line to the last row of the rule
                bottom_d = all(d[y][x] for y in range(td, cy + cbox))
                bottom_m = all(m[y][x] for y in range(tm, cy + cbox))
                if not (bottom_d and bottom_m):
                    hatch_bad += 1
        worst, mean = max(gaps), sum(gaps) / len(gaps)
        within = sum(g <= 1 for g in gaps)
        ok = head_ok and rule_ok and hatch_bad == 0 and worst <= TOL
        exact += only_d[1] == 0 and only_m[1] == 0 and head_ok and rule_ok
        passed += ok
        print("%-10s %dx%d  %s  (above the curve: %d + %d differing pixels; rule: %d + %d; hatching columns not drawn to the rule: %d; "
              "curve top row: worst gap %d (allowed %d), mean %.2f, %d of %d columns within 1 row)" % (
                  name, dw, dh, "OK" if ok else "DIFFERENT", only_d[0], only_m[0], only_d[2], only_m[2], hatch_bad, worst, TOL, mean,
                  within, len(gaps)))
    print("%d of %d images pass (%d of them pixel for pixel identical, the curve included)" % (passed, total, exact))
    return 0 if passed == total else 1


sys.exit(main())
