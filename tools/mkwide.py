#!/usr/bin/env python3
"""Generate double-width (CJK) glyph files data/wide-WxH.bin from Noto Sans CJK.

File layout: "ZTW1", u8 width, u8 height, u16 count (LE), count sorted u16 code
points, then count bitmaps of height * ((width+7)/8) bytes, MSB = left pixel.
zeroterm mmaps these on first use, so they cost no RAM until CJK text appears.
"""
import os, struct, sys
from PIL import Image, ImageDraw, ImageFont

TTC = "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc"
FACE = 2  # 0 JP, 1 KR, 2 SC, 3 TC, 4 HK
# (cell width, cell height, font px, baseline) - width is two terminal cells
SIZES = [(10, 9, 9, 8), (12, 12, 12, 10), (16, 14, 14, 12), (16, 16, 16, 14), (20, 20, 20, 17)]
RANGES = [(0x1100, 0x115F), (0x2E80, 0x303E), (0x3041, 0x33FF), (0x3400, 0x4DBF), (0x4E00, 0x9FFF),
          (0xAC00, 0xD7A3), (0xF900, 0xFAFF), (0xFE30, 0xFE6F), (0xFF01, 0xFF60), (0xFFE0, 0xFFE6)]


def build(w, h, px, base, out):
    f = ImageFont.truetype(TTC, px, index=FACE)
    im = Image.new("L", (w, h), 0)
    d = ImageDraw.Draw(im)
    bpr = (w + 7) // 8

    def raster(ch):
        d.rectangle((0, 0, w, h), fill=0)
        d.text((0, base), ch, font=f, fill=255, anchor="ls")
        raw = im.tobytes()
        o = bytearray(bpr * h)
        for y in range(h):
            for x in range(w):
                if raw[y * w + x] >= 96:
                    o[y * bpr + (x >> 3)] |= 0x80 >> (x & 7)
        return bytes(o)

    notdef = raster(chr(0xFFFF))
    cps, bms = [], []
    for a, b in RANGES:
        for cp in range(a, b + 1):
            g = raster(chr(cp))
            if g == notdef or not any(g):
                continue
            cps.append(cp)
            bms.append(g)
    with open(out, "wb") as fo:
        fo.write(b"ZTW1" + struct.pack("<BBH", w, h, len(cps)))
        fo.write(struct.pack("<%dH" % len(cps), *cps))
        fo.write(b"".join(bms))
    sys.stderr.write("mkwide: %s  %d glyphs  %d KB\n" % (out, len(cps), os.path.getsize(out) // 1024))


if __name__ == "__main__":
    outdir = sys.argv[1] if len(sys.argv) > 1 else "data"
    os.makedirs(outdir, exist_ok=True)
    for w, h, px, base in SIZES:
        build(w, h, px, base, os.path.join(outdir, "wide-%dx%d.bin" % (w, h)))
