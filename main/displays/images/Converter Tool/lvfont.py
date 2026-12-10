"""LVGL-Schriften (lv_font_conv, Format 0, ohne Kerning) lesen und Text wie LVGL 8 setzen."""
import re
from PIL import Image

class LvFont:
    def __init__(self, path):
        src = open(path).read()
        bm = src[src.index('glyph_bitmap[] = {'):]
        bm = bm[bm.index('{') + 1:bm.index('};')]
        bm = re.sub(r'/\*.*?\*/', '', bm, flags=re.S)
        self.bitmap = bytes(int(x, 16) for x in re.findall(r'0x[0-9a-fA-F]+', bm))
        self.glyphs = [tuple(int(v) for v in m) for m in re.findall(
            r'\.bitmap_index = (\d+), \.adv_w = (\d+), \.box_w = (\d+), \.box_h = (\d+), \.ofs_x = (-?\d+), \.ofs_y = (-?\d+)', src)]
        self.cmaps = [tuple(int(v) for v in m) for m in re.findall(
            r'\.range_start = (\d+), \.range_length = (\d+), \.glyph_id_start = (\d+)', src)]
        self.lh = int(re.search(r'line_height = (\d+)', src).group(1))
        self.bl = int(re.search(r'base_line = (\d+)', src).group(1))
        self.bpp = int(re.search(r'\.bpp = (\d+)', src).group(1))
        assert 'kern_dsc = NULL' in src, 'Schrift mit Kerning wird nicht unterstützt'

    def gid(self, ch):
        cp = ord(ch)
        for start, length, first in self.cmaps:
            if start <= cp < start + length:
                return first + cp - start
        return 0

    def adv(self, ch):
        g = self.glyphs[self.gid(ch)]
        return (g[1] + 8) >> 4

    def width(self, text):
        return sum(self.adv(c) for c in text)

    def draw(self, im, x, y, text, color):
        """Text mit Oberkante des Textfelds bei y (wie lv_label), Farbe als RGB"""
        px = im.load()
        pen = x
        maxv = (1 << self.bpp) - 1
        for ch in text:
            idx, adv, bw, bh, ox, oy = self.glyphs[self.gid(ch)]
            gx = pen + ox
            gy = y + (self.lh - self.bl) - bh - oy
            for j in range(bh):
                for i in range(bw):
                    bit = (j * bw + i) * self.bpp
                    byte = self.bitmap[idx + bit // 8]
                    v = (byte >> (8 - self.bpp - bit % 8)) & maxv
                    if not v:
                        continue
                    X, Y = gx + i, gy + j
                    if 0 <= X < im.width and 0 <= Y < im.height:
                        a = v / maxv
                        b = px[X, Y]
                        px[X, Y] = tuple(int(b[k] * (1 - a) + color[k] * a) for k in range(3)) + ((255,) if len(b) == 4 else ())
            pen += (adv + 8) >> 4

    def ink(self, text):
        """oberste und unterste gefüllte Zeile relativ zur Feldoberkante (für Abstände)"""
        top, bot = 999, -999
        for ch in text:
            idx, adv, bw, bh, ox, oy = self.glyphs[self.gid(ch)]
            if bw and bh:
                gy = (self.lh - self.bl) - bh - oy
                top = min(top, gy); bot = max(bot, gy + bh - 1)
        return top, bot
