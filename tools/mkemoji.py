#!/usr/bin/env python3
"""Merge monochrome emoji (U+1F300..U+1FAFF) into data/wide-WxH.bin.

zeroterm stores these emoji in its 16-bit cells as U+E000 + (cp - 0x1F300), so
the glyphs are added under those code points. Safe to run again: old entries
in that range are replaced.

    python3 tools/mkemoji.py NotoEmoji.ttf [datadir]

Font: Noto Emoji (monochrome, SIL OFL),
https://github.com/google/fonts/tree/main/ofl/notoemoji
"""
import glob, os, struct, sys
from PIL import Image, ImageDraw, ImageFont

LO, HI, CELL = 0x1F300, 0x1FAFF, 0xE000


def load(path):
    d = open(path, "rb").read()
    assert d[:4] == b"ZTW1"
    w, h, n = struct.unpack_from("<BBH", d, 4)
    cps = struct.unpack_from("<%dH" % n, d, 8)
    sz = (w + 7) // 8 * h
    off = 8 + 2 * n
    return w, h, {cp: d[off + i * sz: off + (i + 1) * sz] for i, cp in enumerate(cps)}


def raster_all(ttf, w, h):
    px = h if h <= 12 else h - 1
    bpr = (w + 7) // 8
    out = {}
    big_f = ImageFont.truetype(ttf, px * 3)
    tofu = Image.Image()._new(big_f.getmask(chr(0x10FFFD))).tobytes()      # what a missing glyph looks like
    for cp in range(LO, HI + 1):
        ch = chr(cp)
        m = big_f.getmask(ch)
        if m.getbbox() is None or Image.Image()._new(m).tobytes() == tofu:
            continue
        # draw large, then scale down to the cell keeping the aspect ratio
        big = Image.new("L", (px * 4, px * 4), 0)
        ImageDraw.Draw(big).text((px * 2, px * 2), ch, font=big_f, fill=255, anchor="mm")
        bb = big.getbbox()
        if not bb:
            continue
        g = big.crop(bb)
        s = min(w / g.width, h / g.height)
        g = g.resize((max(1, round(g.width * s)), max(1, round(g.height * s))), Image.LANCZOS)
        im = Image.new("L", (w, h), 0)
        im.paste(g, ((w - g.width) // 2, (h - g.height) // 2))
        raw = im.tobytes()
        o = bytearray(bpr * h)
        for y in range(h):
            for x in range(w):
                if raw[y * w + x] >= 100:
                    o[y * bpr + (x >> 3)] |= 0x80 >> (x & 7)
        if any(o):
            out[CELL + cp - LO] = bytes(o)
    return out


def main():
    ttf = sys.argv[1]
    datadir = sys.argv[2] if len(sys.argv) > 2 else "data"
    for path in sorted(glob.glob(os.path.join(datadir, "wide-*.bin"))):
        w, h, gl = load(path)
        gl = {cp: g for cp, g in gl.items() if not CELL <= cp <= CELL + HI - LO}
        em = raster_all(ttf, w, h)
        gl.update(em)
        cps = sorted(gl)
        with open(path, "wb") as fo:
            fo.write(b"ZTW1" + struct.pack("<BBH", w, h, len(cps)))
            fo.write(struct.pack("<%dH" % len(cps), *cps))
            fo.write(b"".join(gl[c] for c in cps))
        sys.stderr.write("mkemoji: %s  +%d emoji  %d KB\n" % (path, len(em), os.path.getsize(path) // 1024))


if __name__ == "__main__":
    main()
