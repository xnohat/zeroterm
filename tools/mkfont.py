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
            or sym(cp) or cp == 0xFFFD)


# Symbol blocks used by TUIs (Claude Code, spinners, prompts): taken from the
# PSF when it has them, otherwise rasterised from SYM_TTF.
SYM = [(0x2030, 0x205F), (0x2070, 0x209F), (0x20A0, 0x20C0), (0x2100, 0x218F), (0x2190, 0x23FF),
       (0x2460, 0x24FF), (0x2500, 0x27FF), (0x2900, 0x29FF), (0x2B00, 0x2BFF)]
def sym(cp):
    return any(a <= cp <= b for a, b in SYM)
SYM_TTF = ["/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
           "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
           "/usr/share/fonts/truetype/freefont/FreeMono.ttf",
           "/usr/share/fonts/truetype/freefont/FreeSerif.ttf"]


def positional(cp):
    """Glyphs whose vertical position matters (bracket pieces, scan lines, box drawing)."""
    return 0x2308 <= cp <= 0x230B or 0x239B <= cp <= 0x23BD or 0x2500 <= cp < 0x2580


def sym_font(w, h, px, base, skip):
    """Rasterise symbols missing from `skip`: rendered 4x, scaled to fit the cell, centred."""
    from PIL import Image, ImageDraw, ImageFont
    SS = 4
    faces = [p for p in SYM_TTF if os.path.exists(p)]
    big = {p: ImageFont.truetype(p, px * SS) for p in faces}
    notdef = {p: bytes(big[p].getmask(chr(0x10FFFD))) for p in faces}
    bpr = (w + 7) // 8
    table = {}
    for a, b in SYM:
        for cp in range(a, b + 1):
            if cp in skip or 0x2580 <= cp < 0x25A0 or 0x2800 <= cp < 0x2900:
                continue  # drawn by box_fix
            ch = chr(cp)
            for p in faces:
                f = big[p]
                m = f.getmask(ch)
                if m.getbbox() is None or bytes(m) == notdef[p]:
                    continue
                x0, y0, x1, y1 = f.getbbox(ch, anchor="ls")
                gw, gh = x1 - x0, y1 - y0
                hi = Image.new("L", (gw, gh), 0)
                ImageDraw.Draw(hi).text((-x0, -y0), ch, font=f, fill=255, anchor="ls")
                # natural size at px, shrunk to fit the cell (never enlarged)
                sc = min(1.0 / SS, w / gw, h / gh)
                nw, nh = max(1, round(gw * sc)), max(1, round(gh * sc))
                small = hi.resize((nw, nh), Image.BOX)
                im = Image.new("L", (w, h), 0)
                if positional(cp):
                    dy = min(max(0, base + round(y0 * sc)), h - nh)
                else:
                    dy = (h - nh) // 2
                im.paste(small, ((w - nw) // 2, dy))
                raw = im.tobytes()
                o = bytearray(bpr * h)
                for y in range(h):
                    for x in range(w):
                        if raw[y * w + x] >= 72:
                            o[y * bpr + (x >> 3)] |= 0x80 >> (x & 7)
                if any(o):
                    table[cp] = bytes(o)
                break
    return table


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
    cps = [c for c in range(0x20, 0x2670) if keep(c) and (only is None or only(c))
           and (not sym(c) or 0x2500 <= c < 0x2580)]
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
    # Claude Code's tree/rule glyphs: draw them as box lines so they join up
    for cp in (0x23BF, 0x23AF):
        table.pop(cp, None)
    light.update({0x23BF: "ru", 0x23AF: "lr"})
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
    # quadrants U+2596..259F: bits = upper-left, upper-right, lower-left, lower-right
    quads = {0x2596: 0b0010, 0x2597: 0b0001, 0x2598: 0b1000, 0x2599: 0b1011, 0x259A: 0b1001,
             0x259B: 0b1110, 0x259C: 0b1101, 0x259D: 0b0100, 0x259E: 0b0110, 0x259F: 0b0111}
    for cp, q in quads.items():
        g = blank()
        for y in range(h):
            for x in range(w):
                bit = (0b1000 if x < w // 2 else 0b0100) >> (0 if y < h // 2 else 2)
                g[y][x] = 1 if q & bit else 0
        table.setdefault(cp, pack(g))
    table.setdefault(0x2594, rect(0, 0, w, max(1, h // 8)))
    table.setdefault(0x2595, rect(w - max(1, w // 8), 0, w, h))
    # braille U+2800..28FF: 2x4 dots, always drawn so spinners look the same at every size
    dot = max(1, min(w // 4, h // 8))
    xs = [w // 4 - dot // 2, 3 * w // 4 - dot // 2]
    ys = [h * (2 * i + 1) // 8 - dot // 2 for i in range(4)]
    order = [(0, 0), (0, 1), (0, 2), (1, 0), (1, 1), (1, 2), (0, 3), (1, 3)]
    for n in range(256):
        g = blank()
        for bit, (cx_, cy_) in enumerate(order):
            if n >> bit & 1:
                for y in range(ys[cy_], ys[cy_] + dot):
                    for x in range(xs[cx_], xs[cx_] + dot):
                        g[y][x] = 1
        table[0x2800 + n] = pack(g)
    for cp, mod in ((0x2591, 4), (0x2592, 2)):
        if cp not in table:
            g = blank()
            for y in range(h):
                for x in range(w):
                    g[y][x] = 1 if (x + y * 2) % mod == 0 else 0
            table[cp] = pack(g)
    # U+23FA (Claude Code's bullet) looks like the font's own black circle
    if 0x25CF in table:
        table[0x23FA] = table[0x25CF]
    if 0xFFFD not in table:
        g = blank()
        for y in range(2, h - 2):
            for x in range(1, w - 1):
                g[y][x] = 1 if (y in (2, h - 3) or x in (1, w - 2)) else 0
        table[0xFFFD] = pack(g)


# Tone marks drawn onto the font's own base letters (ê, ơ, A...), so every size
# gets all 134 precomposed Vietnamese letters in its own style. Most console
# fonts only ship a few of them, and TTF glyphs with two stacked marks do not
# fit in a 12-20 px cell.
MARKS = {0x301: ["..#", ".#."], 0x300: ["#..", ".#."], 0x309: ["##.", "..#", ".#."],
         0x303: [".#.#", "#.#."]}


def viet_compose(w, h, t):
    import unicodedata
    bpr = (w + 7) // 8
    s = max(1, round(h / 13))
    out = {}
    for cp in list(range(0x1EA0, 0x1EFA)) + [0xC0, 0xC1, 0xC3, 0xC8, 0xC9, 0xCC, 0xCD, 0xD2, 0xD3, 0xD5, 0xD9, 0xDA, 0xDD,
                                               0xE0, 0xE1, 0xE3, 0xE8, 0xE9, 0xEC, 0xED, 0xF2, 0xF3, 0xF5, 0xF9, 0xFA, 0xFD]:
        if cp in t and cp < 0x1EA0:
            continue
        d = unicodedata.normalize("NFD", chr(cp))
        tone = [m for m in d[1:] if ord(m) in (0x300, 0x301, 0x303, 0x309, 0x323)]
        if len(tone) != 1:
            continue
        base = unicodedata.normalize("NFC", d.replace(tone[0], ""))
        tone = ord(tone[0])
        bb = t.get(ord(base)) if len(base) == 1 else None
        if bb is None:
            continue
        g = [[bool(bb[y * bpr + (x >> 3)] & (0x80 >> (x & 7))) for x in range(w)] for y in range(h)]
        rows = [y for y in range(h) if any(g[y])]
        cols = [x for x in range(w) if any(g[y][x] for y in range(h))]
        if not rows:
            continue
        top, bot = rows[0], rows[-1]
        cx = (cols[0] + cols[-1] + 1) / 2
        if tone == 0x323:                       # dot below
            need = bot + s + s - (h - 1)        # rows missing at the bottom
            if need > 0:
                if top - need < 0:
                    continue
                g = g[need:] + [[False] * w for _ in range(need)]
                bot -= need
            y0, x0 = bot + 1 + (s if bot + 1 + 2 * s <= h else 0) - (1 if s > 1 and bot + 1 + 2 * s > h else 0), round(cx - s / 2)
            y0 = min(y0, h - s)
            for yy in range(y0, y0 + s):
                for xx in range(x0, x0 + s):
                    if 0 <= xx < w:
                        g[yy][xx] = True
        else:
            pat = MARKS[tone]
            mh, mw = len(pat) * s, len(pat[0]) * s
            if tone == 0x309 and top < mh + s:
                pat = ["##", ".#"]; mh, mw = 2 * s, 2 * s
            need = mh + s - top                 # rows missing above the letter
            free = h - 1 - bot
            if need > 0 and need <= free:
                g = [[False] * w for _ in range(need)] + g[:h - need]
                top += need
                need = 0
            if need > 0:                        # no room: put the mark at the top right
                y0, x0 = 0, w - mw
                for yy in range(0, mh + 1):
                    for xx in range(max(0, x0 - s), w):
                        g[yy][xx] = False
            else:
                y0, x0 = top - s - mh, round(cx - mw / 2)
                if (ord(base) in (0xC2, 0xCA, 0xD4, 0xE2, 0xEA, 0xF4, 0x102, 0x103)) and tone != 0x303:
                    x0 = min(w - mw, x0 + s)    # beside the circumflex / breve peak
            x0 = max(0, min(w - mw, x0))
            for py, line in enumerate(pat):
                for px_, c in enumerate(line):
                    if c == "#":
                        for yy in range(s):
                            for xx in range(s):
                                if 0 <= y0 + py * s + yy < h:
                                    g[y0 + py * s + yy][x0 + px_ * s + xx] = True
        o = bytearray(bpr * h)
        for y in range(h):
            for x in range(w):
                if g[y][x]:
                    o[y * bpr + (x >> 3)] |= 0x80 >> (x & 7)
        out[cp] = bytes(o)
    return out


def main(out):
    fonts = []
    try:
        for label, w, h, px, base in TTF_SIZES:
            fw, fh, t = ttf_font(w, h, px, base)
            t.update(viet_compose(fw, fh, t))
            t.update(sym_font(fw, fh, px, base, t))
            box_fix(fw, fh, t, True)
            fonts.append((label, fw, fh, t))
    except Exception as e:  # PIL or TTF missing: skip the tiny size
        sys.stderr.write("mkfont: skipping TTF sizes (%s)\n" % e)
    for label, names, (px, base) in SIZES:
        w, h, t = psf_font(names)
        if w is None:
            sys.stderr.write("mkfont: missing %s\n" % label)
            continue
        if sum(1 for c in range(0x1EA0, 0x1EFA) if c in t) < 90:     # PSF lacks most of them
            for cp, bits in viet_compose(w, h, t).items():
                if cp not in t:
                    t[cp] = bits
        try:
            for cp, bits in ttf_font(w, h, px, base, viet)[2].items():
                t.setdefault(cp, bits)
        except Exception as e:
            sys.stderr.write("mkfont: no Vietnamese fallback for %s (%s)\n" % (label, e))
        try:
            t.update(sym_font(w, h, px, base, t))
        except Exception as e:
            sys.stderr.write("mkfont: no symbol fallback for %s (%s)\n" % (label, e))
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
