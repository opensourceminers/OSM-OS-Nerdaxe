"""OSM-Display-Theme (Open Source Miners) für den 320x170-Bildschirm (T-Display S3).

Alle sieben Hintergründe werden gezeichnet (4x überabgetastet, dann verkleinert): Kopfleiste mit
Würfel-Logo, Karten mit Rahmen, graue Beschriftungen. Die Werte setzt die Firmware darüber, die
Positionen stehen in UI::applyOsmScreenLayouts() und UI::applyOsmMiningLayout() (main/displays/ui.cpp)
und müssen zu den Koordinaten hier passen.

Aufruf: python3 make_osm_theme.py <ausgabe-ordner> <OpenSans-Bold.ttf>
Danach je Bild: convert_single.py OSM "./Raw Images/<screen>.png" <screen> (im Ordner themes/OSM).
"""
import math
import os
import sys

from PIL import Image, ImageDraw, ImageFont

S = 4  # Überabtastung
BG = (13, 17, 23)
CARD = (22, 27, 34)
BORDER = (48, 54, 61)
ORANGE = (247, 147, 26)
GRAY = (139, 148, 158)
WHITE = (230, 237, 243)


def cube_icon(size):
    """oranges Quadrat mit weißem Würfel wie osm_dark.svg der Weboberfläche"""
    s = size * 4
    ic = Image.new('RGBA', (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(ic)
    d.rounded_rectangle([0, 0, s - 1, s - 1], radius=int(s * 0.25), fill=ORANGE)
    k = s / 40.0
    ox = 7 * k
    sc = 26 * k / 24.0
    P = lambda x, y: (ox + x * sc, ox + y * sc)
    w = max(2, int(1.8 * sc))
    d.line([P(12, 2.5), P(20, 7), P(20, 17), P(12, 21.5), P(4, 17), P(4, 7), P(12, 2.5)], fill='white', width=w,
           joint='curve')
    d.line([P(12, 2.5), P(12, 12)], fill='white', width=w)
    d.line([P(12, 12), P(20, 7.5)], fill='white', width=w)
    d.line([P(12, 12), P(4, 7.5)], fill='white', width=w)
    return ic.resize((size, size), Image.LANCZOS)


class Canvas:
    def __init__(self, font_path):
        self.font_path = font_path
        self.im = Image.new('RGBA', (320 * S, 170 * S), BG + (255,))
        self.d = ImageDraw.Draw(self.im)
        self.overlays = []  # (bild, x, y) nach dem Verkleinern

    def s(self, v):
        return int(round(v * S))

    def font(self, px):
        return ImageFont.truetype(self.font_path, self.s(px))

    def card(self, x0, y0, x1, y1):
        s = self.s
        self.d.rounded_rectangle([s(x0), s(y0), s(x1) - 1, s(y1) - 1], radius=s(6), fill=CARD, outline=BORDER, width=S)

    def topbar(self, title=None):
        s = self.s
        self.d.rectangle([0, 0, s(320), s(22)], fill=CARD)
        self.d.line([0, s(22), s(320), s(22)], fill=BORDER, width=S)
        self.d.line([0, s(22), s(70), s(22)], fill=ORANGE, width=S)
        if title:
            self.text(24, 4, title, 12, WHITE)
        self.overlays.append((cube_icon(16), 4, 3))

    def text(self, x, y, t, px=8.5, fill=GRAY, anchor='la'):
        self.d.text((self.s(x), self.s(y)), t, font=self.font(px), fill=fill, anchor=anchor)

    def hline(self, x0, x1, y):
        self.d.line([self.s(x0), self.s(y), self.s(x1), self.s(y)], fill=BORDER, width=S)

    def logo(self, x, y, icon, text_px, gap=None):
        """Logo mit Schriftzug OPEN SOURCE / MINERS OS (Koordinaten in Bildpunkten)"""
        gap = gap if gap is not None else icon * 0.25
        tx = x + icon + gap
        f = self.font(text_px)
        self.d.text((self.s(tx), self.s(y + icon * 0.25)), "OPEN SOURCE", font=f, fill=WHITE, anchor='lm')
        w = self.d.textlength("MINERS ", font=f) / S
        self.d.text((self.s(tx), self.s(y + icon * 0.75)), "MINERS ", font=f, fill=WHITE, anchor='lm')
        self.d.text((self.s(tx + w), self.s(y + icon * 0.75)), "OS", font=f, fill=ORANGE, anchor='lm')
        self.overlays.append((cube_icon(icon), x, y))

    def done(self):
        im = self.im.resize((320, 170), Image.LANCZOS)
        for ov, x, y in self.overlays:
            im.alpha_composite(ov, (int(x), int(y)))
        return im


def fan(c, cx, cy, r):
    s = c.s
    cx, cy, r = s(cx), s(cy), s(r)
    d = c.d
    d.ellipse([cx - r * 1.3, cy - r * 1.3, cx + r * 1.3, cy + r * 1.3], outline=GRAY, width=max(2, r // 7))
    for k in range(3):
        a0 = math.radians(90 + 120 * k)
        pts = []
        for i in range(41):
            t = i / 40.0
            ang = a0 + t * math.radians(70)
            rad = r * (0.25 + 0.85 * math.sin(math.pi * t) ** 0.6)
            pts.append((cx + math.cos(ang) * rad, cy + math.sin(ang) * rad))
        pts.append((cx, cy))
        d.polygon(pts, fill=ORANGE)
    d.ellipse([cx - r * 0.28, cy - r * 0.28, cx + r * 0.28, cy + r * 0.28], fill=CARD, outline=WHITE,
              width=max(2, r // 7))


def thermo(c, cx, cy):
    s = c.s
    cx, cy = s(cx), s(cy)
    w = 3.2 * S
    c.d.rounded_rectangle([cx - w, cy - 9 * S, cx + w, cy + 4 * S], radius=w, outline=WHITE, width=max(2, S // 2 + 1))
    c.d.ellipse([cx - 5.5 * S, cy + 1 * S, cx + 5.5 * S, cy + 12 * S], fill=ORANGE)
    c.d.rectangle([cx - 1.3 * S, cy - 4 * S, cx + 1.3 * S, cy + 4 * S], fill=ORANGE)


def wifi(c, cx, cy, r, color=ORANGE):
    s = c.s
    cx, cy, r = s(cx), s(cy), s(r)
    for k in (1.0, 0.66, 0.33):
        rr = r * k
        c.d.arc([cx - rr, cy - rr, cx + rr, cy + rr], 225, 315, fill=color, width=max(3, int(r * 0.12)))
    c.d.ellipse([cx - r * 0.09, cy - r * 0.09, cx + r * 0.09, cy + r * 0.09], fill=color)


# ---------------------------------------------------------------- Bildschirme

def initscreen2(fp):
    """Start: großes Logo, darunter der Gerätename (Label der Firmware, y 112)"""
    c = Canvas(fp)
    c.logo(66, 38, 52, 19)
    c.text(160, 142, "opensourceminers.de", 9, GRAY, 'ma')
    c.d.rectangle([0, c.s(167), c.s(320), c.s(170)], fill=ORANGE)
    return c.done()


def splashscreen2(fp):
    """Laden: Logo, Status (Label y 100), Spenden-QR rechts (Canvas 74 px bei 230/46)"""
    c = Canvas(fp)
    c.topbar()
    c.card(4, 27, 214, 166)
    c.card(218, 27, 316, 166)
    c.logo(14, 38, 40, 15)
    c.hline(14, 204, 92)
    c.text(14, 148, "Display UI based on NerdOS by @bitmaker", 8.5)
    c.text(267, 33, "DONATE", 8.5, GRAY, 'ma')
    c.d.rounded_rectangle([c.s(228), c.s(44), c.s(306), c.s(122)], radius=c.s(4), fill=(255, 255, 255))
    c.text(267, 132, "SCAN TO DONATE", 8.5, WHITE, 'ma')
    c.text(267, 146, "BTCPAY", 8.5, ORANGE, 'ma')
    return c.done()


def portalscreen(fp):
    """WLAN-Einrichtung: Anleitung links, SSID-Label bei 14/136"""
    c = Canvas(fp)
    c.topbar("WIFI SETUP")
    c.card(4, 27, 206, 166)
    c.card(210, 27, 316, 166)
    c.text(14, 33, "Unable to connect to the", 12, WHITE)
    c.text(14, 48, "configured WiFi network.", 12, WHITE)
    c.hline(14, 196, 68)
    c.text(14, 75, "1. Connect to the WiFi below", 9.5, GRAY)
    c.text(14, 89, "2. Open 192.168.4.1 in a browser", 9.5, GRAY)
    c.text(14, 103, "3. Enter your WiFi and pool", 9.5, GRAY)
    c.text(14, 124, "WIFI NETWORK (SSID)", 8.5)
    # Telefon mit WLAN-Symbol
    s = c.s
    c.d.rounded_rectangle([s(238), s(38), s(288), s(156)], radius=s(8), outline=WHITE, width=S)
    c.d.rounded_rectangle([s(255), s(42), s(271), s(45)], radius=s(1), fill=GRAY)
    wifi(c, 263, 104, 18)
    return c.done()


def miningscreen2(fp):
    """Mining: Karte A Hashrate/Best Diff/Laufzeit, B Lüfter/Temperatur, C Werte rechtsbündig bei x 309"""
    c = Canvas(fp)
    c.topbar()
    c.card(4, 27, 150, 166)
    c.card(154, 27, 222, 166)
    c.card(226, 27, 316, 166)
    c.text(12, 33, "HASHRATE")
    c.text(142, 64, "TH/s", 11, GRAY, 'rm')
    c.hline(12, 142, 84)
    c.text(12, 91, "BEST DIFF")
    c.text(12, 124, "UPTIME")
    fan(c, 188, 44, 10)
    c.text(188, 76, "RPM", anchor='ma')
    c.hline(160, 216, 92)
    thermo(c, 188, 106)
    c.text(197, 120, "°C", 11, GRAY)
    c.text(188, 148, "TEMP", anchor='ma')
    for i, t in enumerate(["VIN", "VCORE", "IIN", "POWER", "J/TH"]):
        c.text(234, 31 + 26 * i, t)
    return c.done()


def settingsscreen(fp):
    """Einstellungen: links Spannung/Takt/Lüfter/Best Diff, rechts Pool, Port, Hashrate, Shares"""
    c = Canvas(fp)
    c.topbar("SETTINGS")
    c.card(4, 27, 118, 166)
    c.card(122, 27, 316, 166)
    for i, t in enumerate(["VCORE (mV)", "FREQUENCY (MHz)", "FAN (%)", "BEST DIFF"]):
        c.text(12, 31 + 34 * i, t)
    c.text(130, 31, "POOL")
    c.text(130, 62, "PORT")
    c.hline(130, 308, 95)
    c.text(130, 101, "HASHRATE")
    c.text(206, 128, "TH/s", 10, GRAY, 'la')
    c.text(308, 101, "SHARES ACC/REJ", 8.5, GRAY, 'ra')
    return c.done()


def btcscreen(fp):
    """Bitcoin: Kurs groß links, Hashrate und Chiptemperatur rechts"""
    c = Canvas(fp)
    c.topbar("BITCOIN")
    c.card(4, 27, 206, 166)
    c.card(210, 27, 316, 94)
    c.card(210, 99, 316, 166)
    c.text(12, 33, "BTC PRICE (USD)")
    c.d.ellipse([c.s(160), c.s(124), c.s(196), c.s(160)], outline=ORANGE, width=c.s(2))
    c.text(178, 142, "B", 22, ORANGE, 'mm')
    c.text(218, 33, "HASHRATE (TH/s)")
    c.text(218, 105, "CHIP TEMP (°C)")
    return c.done()


def globalStats(fp):
    """Netz: Schwierigkeit, Netz-Hashrate, Blockhöhe, Halving, Gebühren"""
    c = Canvas(fp)
    c.topbar("NETWORK")
    c.card(4, 27, 158, 72)
    c.card(162, 27, 316, 72)
    c.card(4, 76, 158, 121)
    c.card(162, 76, 316, 121)
    c.card(4, 125, 316, 166)
    c.text(12, 31, "DIFFICULTY")
    c.text(170, 31, "HASHRATE (EH/s)")
    c.text(12, 80, "BLOCK HEIGHT")
    c.text(170, 80, "BLOCKS TO HALVING")
    c.text(12, 129, "FEES (sat/vB)")
    for x, t in [(120, "LOW"), (190, "MEDIUM"), (260, "HIGH")]:
        c.text(x, 129, t)
    return c.done()


SCREENS = {
    'initscreen2': initscreen2, 'splashscreen2': splashscreen2, 'portalscreen': portalscreen,
    'miningscreen2': miningscreen2, 'settingsscreen': settingsscreen, 'btcscreen': btcscreen,
    'globalStats': globalStats,
}

if __name__ == '__main__':
    out, font = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    for name, fn in SCREENS.items():
        fn(font).save(os.path.join(out, name + '.png'))
    print('ok')
