#!/usr/bin/env python3
"""compare.py <design.png> <strip.pbm> [out.png|-] [zones]

Compares the 80 x 480 strip of the host render (P4 PBM, 1 = black) with a design image (PNG, 80 x 480, any depth: a pixel
below mid-grey is black). Prints the number of differing pixels. With out.png, writes design | render | difference side by
side at x2 (1 bit PNG). The differences are counted per zone (status y 0-96, nav y 96-384, last y 384-480, rule x 0-2);
zones is a comma list of the zones that must be identical (default: all of them), the exit status is 1 when one of
those differs. No third-party module: zlib and struct only."""
import struct
import sys
import zlib

CHANNELS = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}


def read_png(path):
    data = open(path, "rb").read()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", "not a PNG"
    pos, idat, plte = 8, b"", None
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        pos += 12 + n
        if kind == b"IHDR":
            w, h, depth, ctype = struct.unpack(">IIBB", body[:10])
        elif kind == b"PLTE":
            plte = body
        elif kind == b"IDAT":
            idat += body
    raw = zlib.decompress(idat)
    bits = depth * CHANNELS[ctype]
    stride = (w * bits + 7) // 8
    bpp = max(1, bits // 8)
    rows, prev, p = [], bytearray(stride), 0
    for _ in range(h):
        ftype = raw[p]
        line = bytearray(raw[p + 1:p + 1 + stride])
        p += 1 + stride
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if ftype == 1:
                line[i] = (line[i] + a) & 255
            elif ftype == 2:
                line[i] = (line[i] + b) & 255
            elif ftype == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif ftype == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(line)
        prev = line

    def sample(line, x):
        if depth >= 8:
            return line[x * CHANNELS[ctype] * depth // 8:(x + 1) * CHANNELS[ctype] * depth // 8]
        v = (line[(x * depth) // 8] >> (8 - depth - (x * depth) % 8)) & ((1 << depth) - 1)
        return v

    img = []
    for line in rows:
        row = []
        for x in range(w):
            if ctype == 3:
                idx = sample(line, x)
                r, g, b = plte[idx * 3:idx * 3 + 3]
                lum = (r * 299 + g * 587 + b * 114) // 1000
            elif ctype == 0:
                s = sample(line, x)
                lum = (s[0] if depth >= 8 else s * 255 // ((1 << depth) - 1))
            elif ctype in (2, 6):
                s = sample(line, x)
                lum = (s[0] * 299 + s[1] * 587 + s[2] * 114) // 1000
            else:
                lum = sample(line, x)[0]
            row.append(1 if lum < 128 else 0)
        img.append(row)
    return w, h, img


def read_pbm(path):
    data = open(path, "rb").read()
    assert data.startswith(b"P4\n")
    head = data.split(b"\n", 2)
    w, h = map(int, head[1].split())
    body = head[2]
    stride = (w + 7) // 8
    return w, h, [[(body[y * stride + x // 8] >> (7 - x % 8)) & 1 for x in range(w)] for y in range(h)]


def write_png(path, w, h, rows):
    """1 bit grey PNG; rows hold 1 = black."""
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xffffffff)

    raw = b""
    for y in range(h):
        line = bytearray()
        for x in range(0, w, 8):
            byte = 0
            for i in range(8):
                byte = (byte << 1) | (0 if (x + i < w and rows[y][x + i]) else 1)
            line.append(byte)
        raw += b"\x00" + bytes(line)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 1, 0, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def main():
    dw, dh, design = read_png(sys.argv[1])
    rw, rh, render = read_pbm(sys.argv[2])
    assert (dw, dh) == (80, 480) and (rw, rh) == (80, 480), ((dw, dh), (rw, rh))
    diff = [[design[y][x] ^ render[y][x] for x in range(80)] for y in range(480)]
    n = sum(map(sum, diff))
    bands = {"status": (0, 96), "nav": (96, 384), "last": (384, 480)}
    per = {k: sum(sum(diff[y]) for y in range(a, b)) for k, (a, b) in bands.items()}
    rule = sum(diff[y][x] for y in range(480) for x in range(2))
    wanted = sys.argv[4].split(",") if len(sys.argv) > 4 else list(bands)
    print("%s: %d pixels differ (status %d, nav %d, last %d, rule %d); design black %d, render black %d; must match: %s" % (
        sys.argv[2].rsplit("/", 1)[-1], n, per["status"], per["nav"], per["last"], rule,
        sum(map(sum, design)), sum(map(sum, render)), ",".join(wanted)))
    if len(sys.argv) > 3 and sys.argv[3] != "-":
        scale, gap = 2, 8
        rows = []
        for y in range(480 * scale):
            r = []
            for k, im in enumerate((design, render, diff)):
                r += [im[y // scale][x // scale] for x in range(80 * scale)]
                if k < 2:
                    r += [1 if (y // 4) % 2 else 0] * gap
            rows.append(r)
        write_png(sys.argv[3], 3 * 80 * scale + 2 * gap, 480 * scale, rows)
    return 1 if (any(per[k] for k in wanted) or rule) else 0


sys.exit(main())
