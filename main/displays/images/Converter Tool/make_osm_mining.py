"""OSM-Mining-Bildschirm (320x170) neu gezeichnet, 4x überabgetastet. Positionen müssen zu
UI::applyOsmMiningLayout() in main/displays/ui.cpp passen (siehe LAYOUT)."""
from PIL import Image, ImageDraw, ImageFont
S = 4
BG = (13, 17, 23); CARD = (22, 27, 34); BORDER = (48, 54, 61); BAR = (22, 27, 34)
ORANGE = (247, 147, 26); GRAY = (139, 148, 158); WHITE = (230, 237, 243)

# Karten (x0, y0, x1, y1) in Bildpunkten
TOP = (0, 0, 320, 22)
CARD_A = (4, 27, 150, 166)      # Hashrate, Best Diff, Laufzeit
CARD_B = (154, 27, 222, 166)    # Lüfter, Temperatur
CARD_C = (226, 27, 316, 166)    # Spannungen, Strom, Leistung, Effizienz
ROWS_C = [31 + 26 * i for i in range(5)]   # Oberkante je Zeile in Karte C (Beschriftung)

def draw_mining(font_path, cube_icon):
    W, H = 320 * S, 170 * S
    im = Image.new('RGBA', (W, H), BG + (255,))
    d = ImageDraw.Draw(im)
    s = lambda v: int(round(v * S))
    def card(b):
        d.rounded_rectangle([s(b[0]), s(b[1]), s(b[2]) - 1, s(b[3]) - 1], radius=s(6), fill=CARD, outline=BORDER, width=S)
    # Kopfleiste
    d.rectangle([0, 0, W, s(TOP[3])], fill=BAR)
    d.line([0, s(TOP[3]), W, s(TOP[3])], fill=BORDER, width=S)
    d.line([0, s(TOP[3]), s(70), s(TOP[3])], fill=ORANGE, width=S)
    for b in (CARD_A, CARD_B, CARD_C): card(b)
    cap = ImageFont.truetype(font_path, s(8.5))
    unit = ImageFont.truetype(font_path, s(11))
    def text(x, y, t, f=cap, fill=GRAY, anchor='la'):
        d.text((s(x), s(y)), t, font=f, fill=fill, anchor=anchor)
    def hline(x0, x1, y):
        d.line([s(x0), s(y), s(x1), s(y)], fill=BORDER, width=S)
    # Karte A
    text(12, 33, "HASHRATE")
    text(142, 64, "TH/s", f=unit, anchor='rm')
    hline(12, 142, 84)
    text(12, 91, "BEST DIFF")
    text(12, 124, "UPTIME")
    # Karte B: Lüfter oben, Temperatur unten
    cx = (CARD_B[0] + CARD_B[2]) / 2
    fan(d, s(cx), s(44), s(10))
    text(cx, 76, "RPM", anchor='ma')
    hline(160, 216, 92)
    thermo(d, s(cx), s(106), S)
    text(cx + 9, 120, "°C", f=unit, fill=GRAY, anchor='la')
    text(cx, 148, "TEMP", anchor='ma')
    # Karte C: Beschriftungen
    for y, t in zip(ROWS_C, ["VIN", "VCORE", "IIN", "POWER", "J/TH"]):
        text(234, y, t)
    im = im.resize((320, 170), Image.LANCZOS)
    im.alpha_composite(cube_icon(16), (4, 3))
    return im

def fan(d, cx, cy, r):
    """Lüfter: Ring, drei geschwungene Flügel, Nabe"""
    import math
    d.ellipse([cx - r * 1.3, cy - r * 1.3, cx + r * 1.3, cy + r * 1.3], outline=GRAY, width=max(2, r // 7))
    for k in range(3):
        a0 = math.radians(90 + 120 * k)
        pts = []
        for i in range(0, 41):
            t = i / 40.0
            # Flügel: Außenkante als Bogen, Innenkante zurück zur Nabe
            ang = a0 + t * math.radians(70)
            rad = r * (0.25 + 0.85 * math.sin(math.pi * t) ** 0.6)
            pts.append((cx + math.cos(ang) * rad, cy + math.sin(ang) * rad))
        pts.append((cx, cy))
        d.polygon(pts, fill=ORANGE)
    d.ellipse([cx - r * 0.28, cy - r * 0.28, cx + r * 0.28, cy + r * 0.28], fill=CARD, outline=WHITE, width=max(2, r // 7))

def thermo(d, cx, cy, S):
    """Thermometer: Röhre und Kugel"""
    w = 3.2 * S
    d.rounded_rectangle([cx - w, cy - 9 * S, cx + w, cy + 4 * S], radius=w, outline=WHITE, width=max(2, S // 2 + 1))
    d.ellipse([cx - 5.5 * S, cy + 1 * S, cx + 5.5 * S, cy + 12 * S], fill=ORANGE)
    d.rectangle([cx - 1.3 * S, cy - 4 * S, cx + 1.3 * S, cy + 4 * S], fill=ORANGE)
