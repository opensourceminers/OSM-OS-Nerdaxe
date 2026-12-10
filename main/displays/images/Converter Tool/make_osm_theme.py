"""Erzeugt das OSM-Display-Theme (320x170) aus dem Generic-Theme von NerdOS.
Farben: Hintergrund #0d1117, dunkle Kästen #21262d, graue Flächen -> OSM-Orange #f7931a, helle Flächen bleiben.
Logo: oranges Quadrat mit weißem Würfel, "OPEN SOURCE / MINERS OS" (wie osm_dark.svg der Weboberfläche)."""
import sys, os, math
from PIL import Image, ImageDraw, ImageFont
SRC, DST, FONT = sys.argv[1], sys.argv[2], sys.argv[3]
os.makedirs(DST, exist_ok=True)
ORANGE = (247, 147, 26)
BG = (13, 17, 23)
PANEL = (33, 38, 45)

def recolor(im):
    im = im.convert('RGBA'); px = im.load()
    for y in range(im.height):
        for x in range(im.width):
            r, g, b, a = px[x, y]
            if max(r, g, b) - min(r, g, b) > 24:      # farbige Elemente (Bitcoin-Logo, Warnfarben) bleiben
                continue
            L = (r + g + b) / 3
            if L <= 35:
                f = L / 22; c = tuple(min(255, int(v * f)) for v in BG)
            elif L <= 85:
                f = L / 54; c = tuple(min(255, int(v * f)) for v in PANEL)
            elif L <= 185:
                f = L / 120; c = tuple(min(255, int(v * f)) for v in ORANGE)
            else:
                c = (r, g, b)
            px[x, y] = c + (a,)
    return im

def cube_icon(size):
    s = size * 4                                   # überabtasten, dann verkleinern
    ic = Image.new('RGBA', (s, s), (0, 0, 0, 0)); d = ImageDraw.Draw(ic)
    d.rounded_rectangle([0, 0, s - 1, s - 1], radius=int(s * 0.25), fill=ORANGE)
    k = s / 40.0; ox = 7 * k; sc = 26 * k / 24.0
    P = lambda x, y: (ox + x * sc, ox + y * sc)
    w = max(2, int(1.8 * sc))
    hexa = [P(12, 2.5), P(20, 7), P(20, 17), P(12, 21.5), P(4, 17), P(4, 7), P(12, 2.5)]
    d.line(hexa, fill='white', width=w, joint='curve')
    d.line([P(12, 2.5), P(12, 12)], fill='white', width=w)
    d.line([P(12, 12), P(20, 7.5)], fill='white', width=w)
    d.line([P(12, 12), P(4, 7.5)], fill='white', width=w)
    return ic.resize((size, size), Image.LANCZOS)

def logo(im, x, y, icon, text_px, gap=None):
    d = ImageDraw.Draw(im)
    im.alpha_composite(cube_icon(icon), (x, y))
    f = ImageFont.truetype(FONT, text_px)
    gap = gap if gap is not None else int(icon * 0.25)
    tx = x + icon + gap
    lh = icon / 2
    d.text((tx, y + lh * 0.5), "OPEN SOURCE", font=f, fill='white', anchor='lm')
    w = d.textlength("MINERS ", font=f)
    d.text((tx, y + lh * 1.5), "MINERS ", font=f, fill='white', anchor='lm')
    d.text((tx + w, y + lh * 1.5), "OS", font=f, fill=ORANGE, anchor='lm')

def load(name): return recolor(Image.open(os.path.join(SRC, name)))

# Start (Splash 1): großes Logo mittig im dunklen Bereich
im = load('initscreen2.png'); logo(im, 46, 26, 56, 20); im.save(os.path.join(DST, 'initscreen2.png'))
# Laden (Splash 2): Logo oben links (statt Gerätename); Hinweis und Spendenfeld bleiben
im = load('splashscreen2.png'); logo(im, 10, 14, 40, 15); im.save(os.path.join(DST, 'splashscreen2.png'))
# Mining: kleines Logo oben links (statt Gerätename)
# Mining: neu gezeichnet (Karten), Positionen passend zu UI::applyOsmMiningLayout()
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_osm_mining
make_osm_mining.draw_mining(FONT, cube_icon).save(os.path.join(DST, 'miningscreen2.png'))
# WLAN-Portal: Tippfehler im Hinweis ersetzen
im = load('portalscreen.png'); d = ImageDraw.Draw(im)
# alten Text entfernen: Hintergrundverlauf zwischen Zeile 63 und 101 neu aufbauen
px = im.load()
for x in range(0, 200):
    top, bot = px[x, 63], px[x, 101]
    for y in range(64, 101):
        t = (y - 63) / 38
        px[x, y] = tuple(int(top[i] * (1 - t) + bot[i] * t) for i in range(4))
f = ImageFont.truetype(FONT, 12)
d.text((24, 70), "Unable to connect to the", font=f, fill='white')
d.text((24, 85), "configured network", font=f, fill='white')
logo(im, 10, 8, 26, 10)
im.save(os.path.join(DST, 'portalscreen.png'))
for n in ('btcscreen.png', 'settingsscreen.png', 'globalStats.png'):
    load(n).save(os.path.join(DST, n))
print('ok')
