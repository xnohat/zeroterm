#!/usr/bin/env python3
"""Generate src/fonts.c from the PSF console fonts shipped by console-setup.

Each size merges several codesets (Vietnamese first, then Uni2/Lat15) so one
table covers ASCII, Vietnamese, Latin-1/2, box drawing and block elements.
Terminus lacks Vietnamese, so those glyphs (and the whole tiny 5x9 size) are
rasterised from DejaVu Sans Mono with PIL when it is available.
"""
import gzip, struct, sys, os

CF = "/usr/share/consolefonts"
# (label, [psf basenames in priority order])
SIZES = [
    ("6x12",  ["Uni2-Terminus12x6", "Lat15-Terminus12x6", "Vietnamese-Terminus12x6"], (10, 10)),
    ("8x14",  ["Uni2-Terminus14", "Lat15-Terminus14", "Vietnamese-Fixed14"], (13, 11)),
    ("8x16",  ["Uni2-Terminus16", "Lat15-Terminus16", "Vietnamese-Fixed16"], (13, 12)),
    ("10x20", ["Uni2-Terminus20x10", "Lat15-Terminus20x10", "Vietnamese-Terminus20x10"], (16, 15)),
    ("12x24", ["Uni2-Terminus24x12", "Lat15-Terminus24x12", "Vietnamese-Terminus24x12"], (20, 19)),
    ("16x32", ["Uni2-Terminus32x16", "Lat15-Terminus32x16", "Vietnamese-Terminus32x16"], (26, 25)),
]
# Terminus has no Vietnamese: missing glyphs in these ranges come from the TTF.
def viet(cp):
    return 0x1EA0 <= cp < 0x1F00 or cp in (0x102, 0x103, 0x110, 0x111, 0x128, 0x129, 0x168, 0x169,
                                           0x1A0, 0x1A1, 0x1AF, 0x1B0, 0x20AB)
TTF_SIZES = [  # (label, w, h, ttf px size, baseline)
    ("5x9", 5, 9, 8, 7),
]
TTF = ["/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
       "/usr/share/APPLaunch/share/font/DejaVuSansMono.ttf"]


def read_psf(path):
    """Return (w, h, {codepoint: bytes}) for a PSF1/PSF2 file."""
    d = gzip.open(path, "rb").read()
    out = {}
    if d[:4] == b"\x72\xb5\x4a\x86":  # PSF2
        (_, hdr, flags, n, bpg, h, w) = struct.unpack_from("<7I", d, 4)
        glyphs = [d[hdr + i * bpg: hdr + (i + 1) * bpg] for i in range(n)]
        if flags & 1:
            p, g = hdr + n * bpg, 0
            seq = False
            buf = b""
            while p < len(d) and g < n:
                b = d[p]
                if b == 0xFF:
                    for ch in buf.decode("utf-8", "ignore"):
                        out.setdefault(ord(ch), glyphs[g])
                    buf, seq, g = b"", False, g + 1
                elif b == 0xFE:
                    for ch in buf.decode("utf-8", "ignore"):
                        out.setdefault(ord(ch), glyphs[g])
                    buf, seq = b"", True
                elif not seq:
                    buf += bytes([b])
                p += 1
        else:
            for i, gl in enumerate(glyphs):
                out[i] = gl
        return w, h, out
    if d[:2] == b"\x36\x04":  # PSF1
        mode, h = d[2], d[3]
        n = 512 if mode & 1 else 256
        glyphs = [d[4 + i * h: 4 + (i + 1) * h] for i in range(n)]
        if mode & 2:
            p, g, seq = 4 + n * h, 0, False
            while p + 1 < len(d) and g < n:
                (u,) = struct.unpack_from("<H", d, p)
                p += 2
                if u == 0xFFFF:
                    g, seq = g + 1, False
                elif u == 0xFFFE:
                    seq = True
                elif not seq:
                    out.setdefault(u, glyphs[g])
        else:
            for i, gl in enumerate(glyphs):
                out[i] = gl
        return 8, h, out
    raise ValueError("not a PSF font: " + path)


def keep(cp):
    return (0x20 <= cp < 0x7F or 0xA0 <= cp < 0x250 or 0x370 <= cp < 0x460
            or 0x1EA0 <= cp < 0x1F00 or 0x2010 <= cp < 0x2028 or cp in (0x20AB, 0x20AC, 0x2122)
            or 0x2190 <= cp < 0x21A0 or 0x2200 <= cp < 0x2270
            or 0x2500 <= cp < 0x25A0 or 0x25A0 <= cp < 0x2600 or 0x2600 <= cp < 0x2670
            or cp == 0xFFFD)


def psf_font(names):
    w = h = None
    table = {}
    for n in names:
        p = os.path.join(CF, n + ".psf.gz")
        if not os.path.exists(p):
            continue
        fw, fh, g = read_psf(p)
        if w is None:
            w, h = fw, fh
        if (fw, fh) != (w, h):
            continue
        for cp, bits in g.items():
            if keep(cp):
                table.setdefault(cp, bits)
    return w, h, table


def ttf_font(w, h, px, base, only=None):
    from PIL import Image, ImageDraw, ImageFont
    path = next(p for p in TTF if os.path.exists(p))
    f = ImageFont.truetype(path, px)
    table = {}
    cps = [c for c in range(0x20, 0x2670) if keep(c) and (only is None or only(c))]
    bpr = (w + 7) // 8
    for cp in cps:
        ch = chr(cp)
        if f.getmask(ch, mode="1").getbbox() is None and cp != 0x20:
            continue
        im = Image.new("1", (w, h), 0)
        ImageDraw.Draw(im).text((0, base), ch, font=f, fill=1, anchor="ls")
        rows = bytearray()
        px_ = im.load()
        for y in range(h):
            for bx in range(bpr):
                b = 0
                for i in range(8):
                    if bx * 8 + i < w and px_[bx * 8 + i, y]:
                        b |= 0x80 >> i
                rows.append(b)
        table[cp] = bytes(rows)
    return w, h, table


def box_fix(w, h, table, force=False):
    """Draw box-drawing/block glyphs procedurally so lines always join."""
    bpr = (w + 7) // 8

    def blank():
        return [[0] * w for _ in range(h)]

    def pack(g):
        o = bytearray()
        for y in range(h):
            for bx in range(bpr):
                b = 0
                for i in range(8):
                    x = bx * 8 + i
                    if x < w and g[y][x]:
                        b |= 0x80 >> i
                o.append(b)
        return bytes(o)

    cx, cy = w // 2, h // 2
    # light lines: (left, right, up, down)
    light = {0x2500: "lr", 0x2502: "ud", 0x250C: "rd", 0x2510: "ld", 0x2514: "ru", 0x2518: "lu",
             0x251C: "udr", 0x2524: "udl", 0x252C: "lrd", 0x2534: "lru", 0x253C: "lrud",
             0x256D: "rd", 0x256E: "ld", 0x2570: "ru", 0x256F: "lu",
             0x2574: "l", 0x2575: "u", 0x2576: "r", 0x2577: "d"}
    for cp, dirs in light.items():
        if cp in table and cp < 0x256D and not force:
            continue
        g = blank()
        for d in dirs:
            if d == "l":
                for x in range(0, cx + 1): g[cy][x] = 1
            if d == "r":
                for x in range(cx, w): g[cy][x] = 1
            if d == "u":
                for y in range(0, cy + 1): g[y][cx] = 1
            if d == "d":
                for y in range(cy, h): g[y][cx] = 1
        table[cp] = pack(g)
    # block elements
    def rect(x0, y0, x1, y1):
        g = blank()
        for y in range(y0, y1):
            for x in range(x0, x1):
                g[y][x] = 1
        return pack(g)
    table.setdefault(0x2588, rect(0, 0, w, h))
    table.setdefault(0x2580, rect(0, 0, w, h // 2))
    table.setdefault(0x2584, rect(0, h // 2, w, h))
    table.setdefault(0x258C, rect(0, 0, w // 2, h))
    table.setdefault(0x2590, rect(w // 2, 0, w, h))
    for i in range(1, 8):
        table.setdefault(0x2580 + i, rect(0, h - (h * i + 4) // 8, w, h))
        table.setdefault(0x2590 - i, rect(0, 0, max(1, (w * i + 4) // 8), h))
    for cp, mod in ((0x2591, 4), (0x2592, 2)):
        if cp not in table:
            g = blank()
            for y in range(h):
                for x in range(w):
                    g[y][x] = 1 if (x + y * 2) % mod == 0 else 0
            table[cp] = pack(g)
    if 0xFFFD not in table:
        g = blank()
        for y in range(2, h - 2):
            for x in range(1, w - 1):
                g[y][x] = 1 if (y in (2, h - 3) or x in (1, w - 2)) else 0
        table[0xFFFD] = pack(g)


def main(out):
    fonts = []
    try:
        for label, w, h, px, base in TTF_SIZES:
            fw, fh, t = ttf_font(w, h, px, base)
            box_fix(fw, fh, t, True)
            fonts.append((label, fw, fh, t))
    except Exception as e:  # PIL or TTF missing: skip the tiny size
        sys.stderr.write("mkfont: skipping TTF sizes (%s)\n" % e)
    for label, names, (px, base) in SIZES:
        w, h, t = psf_font(names)
        if w is None:
            sys.stderr.write("mkfont: missing %s\n" % label)
            continue
        try:
            for cp, bits in ttf_font(w, h, px, base, viet)[2].items():
                t.setdefault(cp, bits)
        except Exception as e:
            sys.stderr.write("mkfont: no Vietnamese fallback for %s (%s)\n" % (label, e))
        fonts.append((label, w, h, t))
    if not fonts:
        sys.exit("mkfont: no fonts found")
    with open(out, "w") as f:
        f.write("/* Generated by tools/mkfont.py - do not edit. */\n#include \"zt.h\"\n\n")
        for i, (label, w, h, t) in enumerate(fonts):
            box_fix(w, h, t)
            cps = sorted(t)
            f.write("static const uint16_t cp%d[] = {" % i)
            f.write(",".join(str(c) for c in cps))
            f.write("};\nstatic const uint8_t bm%d[] = {" % i)
            f.write(",".join(str(b) for c in cps for b in t[c]))
            f.write("};\n")
        f.write("\nconst struct font zt_fonts[] = {\n")
        for i, (label, w, h, t) in enumerate(fonts):
            f.write("  {\"%s\", %d, %d, %d, cp%d, bm%d},\n" % (label, w, h, len(t), i, i))
        f.write("};\nconst int zt_nfonts = %d;\n" % len(fonts))
    for label, w, h, t in fonts:
        sys.stderr.write("mkfont: %-6s %4d glyphs  %dx%d cells on 320x170\n"
                         % (label, len(t), 320 // w, 170 // h))


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "src/fonts.c")
