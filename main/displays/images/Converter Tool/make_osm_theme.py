"""OSM-Display-Theme: eine Beschreibung je Bildschirm -> Hintergrund-PNG, Vorschau und C-Positionstabelle.

Aufruf (im Ordner "Converter Tool", Pillow nötig):
    python3 make_osm_theme.py ../fonts_osm ausgabe
Dann ausgabe/*.png (ohne vorschau_*) nach ../themes/OSM/Raw Images kopieren, je Bild
convert_single.py OSM "./Raw Images/<screen>.png" <screen> im Ordner themes/OSM ausführen und
ausgabe/osm_layout.inc nach main/displays/osm_layout.inc kopieren.
Schriften: lv_font_conv 1.5.2 --font fonts_originals/OpenSans-Bold.ttf --range 0x20-0x7E,0xB0
--bpp 4 --format lvgl --no-compress --no-kerning --size N (Kopf der Dateien in fonts_osm).

Raster 320x170: Rand 4 px, Abstand zwischen Karten 4 px, Kopfleiste 0..21, Karten ab y 26.
In jeder Karte: Beschriftung (osm_font_11, grau) 5 px unter der Kartenoberkante, Innenabstand 8 px.
Texte werden mit den LVGL-Schriften der Firmware gesetzt (lvfont.py), Label-Positionen gelten für
lv_label mit fester Breite, Textausrichtung und LV_LABEL_LONG_DOT.
"""
import math
import os
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from lvfont import LvFont  # noqa: E402

BG = (13, 17, 23)
CARD = (22, 27, 34)
BORDER = (48, 54, 61)
ORANGE = (247, 147, 26)
GRAY = (139, 148, 158)
WHITE = (230, 237, 243)
S = 4

# Anzeigenamen aller Boards (Board::m_displayName); die Felder für den Gerätenamen müssen den längsten fassen
DEVICE_NAMES = ["Nexus S1", "Nerdaxe", "Nerdaxe Gamma", "Nerdaxe Gaia", "Gaia Copper Pro", "NerdQaxe +", "NerdQaxe ++",
                "NerdOctaxe", "NerdOctaxe +", "NerdHaxe Gamma", "NerdEKO", "NerdQX", "Q1370", "Q1373"]
LONGEST_NAME = "NerdHaxe Gamma"  # in osm_font_13 der breiteste; check() prüft alle DEVICE_NAMES

FONTS = {}
FONT_DIR = os.path.join(HERE, "..", "fonts_osm")


def font(size):
    if size not in FONTS:
        FONTS[size] = LvFont(os.path.join(FONT_DIR, f'osm_font_{size}.c'))
    return FONTS[size]


def cube_icon(size):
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


class Screen:
    def __init__(self, name):
        self.name = name
        self.big = Image.new('RGBA', (320 * S, 170 * S), BG + (255,))
        self.d = ImageDraw.Draw(self.big)
        self.texts = []      # (x, y, text, size, color, w, align) in das Bild gebrannt
        self.icons = []      # (bild, x, y)
        self.labels = []     # (member, x, y, w, align, size, color, beispiel)

    # --- Formen (überabgetastet) ---
    def s(self, v):
        return int(round(v * S))

    def card(self, x0, y0, x1, y1):
        s = self.s
        self.d.rounded_rectangle([s(x0), s(y0), s(x1) - 1, s(y1) - 1], radius=s(5), fill=CARD, outline=BORDER, width=S)

    def hline(self, x0, x1, y):
        self.d.line([self.s(x0), self.s(y) + S // 2, self.s(x1), self.s(y) + S // 2], fill=BORDER, width=S)

    def vline(self, x, y0, y1):
        self.d.line([self.s(x) + S // 2, self.s(y0), self.s(x) + S // 2, self.s(y1)], fill=BORDER, width=S)

    def topbar(self, title=None):
        s = self.s
        self.d.rectangle([0, 0, s(320), s(21)], fill=CARD)
        self.d.rectangle([0, s(21), s(320), s(22) - 1], fill=BORDER)
        self.d.rectangle([0, s(21), s(64), s(22) - 1], fill=ORANGE)
        self.icons.append((cube_icon(15), 4, 3))
        if title:
            self.text(24, 6, title, 13, WHITE)

    # --- Text ---
    def text(self, x, y, t, size=11, color=GRAY, w=None, align='left'):
        self.texts.append((x, y, t, size, color, w, align))

    def caption(self, x, y, t, w=None, align='left'):
        self.text(x, y, t, 11, GRAY, w, align)

    def label(self, member, x, y, w, align, size, color, sample):
        self.labels.append((member, x, y, w, align, size, color, sample))

    def logo(self, x, y, icon, size, gap=None):
        """Würfel und OPEN SOURCE / MINERS OS, beide Zeilen mittig zum Würfel"""
        f = font(size)
        gap = gap if gap is not None else max(6, icon // 4)
        tx = x + icon + gap
        top, bot = f.ink('OPEN')
        ink_h = bot - top + 1
        spacing = max(3, icon - 2 * ink_h) // 3
        block = 2 * ink_h + spacing
        y1 = y + (icon - block) // 2 - top
        self.text(tx, y1, "OPEN SOURCE", size, WHITE)
        self.text(tx, y1 + ink_h + spacing, "MINERS ", size, WHITE)
        self.text(tx + f.width("MINERS "), y1 + ink_h + spacing, "OS", size, ORANGE)
        self.icons.append((cube_icon(icon), x, y))
        return tx + f.width("OPEN SOURCE")

    # --- Ausgabe ---
    def _draw_text(self, im, x, y, t, size, color, w, align):
        f = font(size)
        tw = f.width(t)
        if w is not None:
            if align == 'center':
                x = x + (w - tw) // 2
            elif align == 'right':
                x = x + w - tw
        f.draw(im, x, y, t, color)

    def background(self):
        im = self.big.resize((320, 170), Image.LANCZOS)
        for ic, x, y in self.icons:
            im.alpha_composite(ic, (x, y))
        for t in self.texts:
            self._draw_text(im, *t)
        return im

    def preview(self, extra=None):
        im = self.background()
        for member, x, y, w, align, size, color, sample in self.labels:
            self._draw_text(im, x, y, sample, size, color, w, align)
        if extra:
            extra(im)
        return im

    def check(self):
        """Label-Breite reicht für das Beispiel?"""
        msgs = []
        for member, x, y, w, align, size, color, sample in self.labels:
            samples = DEVICE_NAMES if sample == LONGEST_NAME else [sample]
            for t in samples:
                tw = font(size).width(t)
                if tw > w:
                    msgs.append(f'{self.name}: {member} "{t}" {tw} px > Feld {w} px')
        return msgs

    def c_code(self):
        al = {'left': 'LV_TEXT_ALIGN_LEFT', 'center': 'LV_TEXT_ALIGN_CENTER', 'right': 'LV_TEXT_ALIGN_RIGHT'}
        out = [f'    // {self.name}']
        for member, x, y, w, align, size, color, sample in self.labels:
            out.append(f'    osm_place({member}, {x}, {y}, {w}, {al[align]}, &osm_font_{size}, 0x{color[0]:02X}{color[1]:02X}{color[2]:02X});')
        return '\n'.join(out)


# ------------------------------------------------------------------ Bildschirme

def initscreen2():
    sc = Screen('initscreen2')
    right = sc.logo(0, 0, 54, 20)        # erst messen, dann mittig setzen
    sc.texts.clear(); sc.icons.clear()
    width = right
    sc.logo((320 - width) // 2, 34, 54, 20)
    sc.label('lbInitDevice', 60, 104, 200, 'center', 16, GRAY, LONGEST_NAME)
    sc.text(60, 140, "opensourceminers.de", 11, GRAY, 200, 'center')
    sc.d.rectangle([0, sc.s(166), sc.s(320), sc.s(170)], fill=ORANGE)
    return sc


def splashscreen2():
    sc = Screen('splashscreen2')
    sc.topbar()
    sc.label('lbSplashDevice', 24, 6, 160, 'left', 13, WHITE, LONGEST_NAME)
    sc.card(4, 26, 212, 166)
    sc.card(216, 26, 316, 166)
    sc.logo(14, 38, 42, 16)
    sc.hline(12, 204, 92)
    sc.caption(14, 100, "STATUS")
    sc.label('ui_lbConnect', 14, 115, 190, 'left', 13, WHITE, 'Connecting to WiFi...')
    sc.text(14, 147, "UI based on NerdOS by @bitmaker", 11, GRAY)
    sc.caption(216, 31, "DONATE", 100, 'center')
    s = sc.s
    sc.d.rounded_rectangle([s(226), s(46), s(306), s(126)], radius=s(4), fill=(255, 255, 255))
    sc.text(216, 134, "SCAN TO DONATE", 11, WHITE, 100, 'center')
    sc.text(216, 148, "BTCPAY", 11, ORANGE, 100, 'center')
    return sc


def portalscreen():
    sc = Screen('portalscreen')
    sc.topbar("WIFI SETUP")
    sc.card(4, 26, 230, 166)
    sc.card(234, 26, 316, 166)
    sc.text(14, 33, "No connection to the", 16, WHITE)
    sc.text(14, 51, "configured WiFi network.", 16, WHITE)
    sc.hline(12, 222, 74)
    sc.text(14, 81, "1. Connect to the WiFi below", 11, GRAY)
    sc.text(14, 95, "2. Open 192.168.4.1 in a browser", 11, GRAY)
    sc.text(14, 109, "3. Enter your WiFi and pool", 11, GRAY)
    sc.caption(14, 127, "WIFI NETWORK (SSID)")
    sc.label('ui_lbSSID', 14, 142, 208, 'left', 16, ORANGE, 'Nexus-S1_A1B2')
    s = sc.s
    sc.d.rounded_rectangle([s(252), s(40), s(298), s(152)], radius=s(7), outline=WHITE, width=S)
    sc.d.rounded_rectangle([s(268), s(44), s(282), s(47)], radius=s(1), fill=GRAY)
    cx, cy, r = s(275), s(104), s(17)
    for k in (1.0, 0.66, 0.33):
        rr = r * k
        sc.d.arc([cx - rr, cy - rr, cx + rr, cy + rr], 225, 315, fill=ORANGE, width=int(r * 0.13))
    sc.d.ellipse([cx - r * 0.1, cy - r * 0.1, cx + r * 0.1, cy + r * 0.1], fill=ORANGE)
    return sc


def miningscreen2():
    sc = Screen('miningscreen2')
    sc.topbar()
    sc.label('lbMiningDevice', 24, 6, 124, 'left', 13, WHITE, LONGEST_NAME)
    sc.label('ui_lbIP', 150, 6, 98, 'center', 11, GRAY, '192.168.100.100')
    sc.label('ui_lbASIC', 250, 6, 44, 'right', 11, GRAY, 'BM1373')
    # Zeile A (26..86): Hashrate mittig als Block "Zahl TH/s" | Temperatur und Lüfter
    sc.card(4, 26, 196, 86)
    sc.caption(12, 31, "HASHRATE")
    sc.label('ui_lbHashrate', 12, 46, 118, 'right', 40, ORANGE, '11.04')
    sc.text(136, 63, "TH/s", 16, GRAY)
    sc.card(200, 26, 316, 86)
    sc.vline(258, 33, 79)
    sc.caption(200, 31, "TEMP", 58, 'center')
    sc.caption(258, 31, "FAN", 58, 'center')
    sc.label('ui_lbTemp', 200, 46, 58, 'center', 20, WHITE, '60')
    sc.label('ui_lbRPM', 258, 46, 58, 'center', 20, WHITE, '1520')
    sc.text(200, 66, "°C", 11, GRAY, 58, 'center')
    sc.text(258, 66, "RPM", 11, GRAY, 58, 'center')
    # Zeile B (90..166): Best Diff und Laufzeit | Leistung und Effizienz | Spannungen und Strom
    for x0, x1, items in [(4, 96, [("BEST DIFF", 'ui_lbBestDifficulty', '14.1M', WHITE),
                                   ("UPTIME", 'ui_lbTime', '12d 23:59', WHITE)]),
                          (100, 196, [("POWER", 'ui_lbPower', '165.2 W', WHITE),
                                      ("EFFICIENCY", 'ui_lbEficiency', '15.0 J/TH', ORANGE)])]:
        sc.card(x0, 90, x1, 166)
        for k, (cap, member, sample, color) in enumerate(items):
            y = 95 + 33 * k
            sc.caption(x0 + 8, y, cap)
            sc.label(member, x0 + 8, y + 12, x1 - x0 - 16, 'left', 16, color, sample)
    sc.card(200, 90, 316, 166)
    for i, (cap, member, sample) in enumerate([("VIN", 'ui_lbVinput', '11.91 V'), ("VCORE", 'ui_lbVcore', '1175 mV'),
                                               ("IIN", 'ui_lbIntensidad', '13.80 A')]):
        y = 98 + 23 * i
        sc.caption(208, y + 1, cap)
        sc.label(member, 248, y, 60, 'right', 13, WHITE, sample)
        if i:
            sc.hline(208, 308, y - 6)
    return sc


def settingsscreen():
    sc = Screen('settingsscreen')
    sc.topbar("SETTINGS")
    sc.label('ui_lbIPSet', 160, 6, 148, 'right', 11, GRAY, '192.168.20.96')
    # Pool über die ganze Breite
    sc.card(4, 26, 316, 70)
    sc.caption(12, 31, "POOL")
    sc.label('ui_lbPoolNr', 46, 31, 20, 'left', 11, ORANGE, '1')
    sc.label('ui_lbPoolSet', 12, 46, 228, 'left', 16, WHITE, 'pool.bitaxe.de')
    sc.caption(248, 31, "PORT", 60, 'right')
    sc.label('ui_lbPortSet', 248, 46, 60, 'right', 16, WHITE, '3333')
    # Spannung, Takt, Lüfter, Best Diff
    for i, (cap, member, sample) in enumerate([("VCORE (mV)", 'ui_lbVcoreSet', '1175'),
                                               ("FREQ (MHz)", 'ui_lbFreqSet', '800'),
                                               ("FAN (%)", 'ui_lbFanSet', 'PID'),
                                               ("BEST DIFF", 'ui_lbBestDifficultySet', '14.1M')]):
        x0 = 4 + 79 * i
        sc.card(x0, 74, x0 + 75, 118)
        sc.caption(x0 + 8, 79, cap)
        sc.label(member, x0 + 8, 93, 60, 'left', 20, WHITE, sample)
    # Hashrate und Shares
    sc.card(4, 122, 158, 166)
    sc.caption(12, 127, "HASHRATE")
    sc.label('ui_lbHashrateSet', 12, 141, 52, 'right', 20, ORANGE, '11.04')
    sc.text(68, 147, "TH/s", 13, GRAY)
    sc.card(162, 122, 316, 166)
    sc.caption(170, 127, "SHARES ACC / REJ")
    sc.label('ui_lbShares', 170, 141, 138, 'left', 20, WHITE, '1234/0')
    return sc


def btcscreen():
    sc = Screen('btcscreen')
    sc.topbar("BITCOIN")
    sc.card(4, 26, 316, 118)
    sc.caption(12, 31, "BTC PRICE (USD)")
    sc.label('ui_lblBTCPrice', 12, 52, 296, 'center', 40, WHITE, '47605$')
    sc.card(4, 122, 158, 166)
    sc.caption(12, 127, "HASHRATE")
    sc.label('ui_lblHashPrice', 12, 141, 52, 'right', 20, ORANGE, '11.04')
    sc.text(68, 147, "TH/s", 13, GRAY)
    sc.card(162, 122, 316, 166)
    sc.caption(170, 127, "CHIP TEMP")
    sc.label('ui_lblTempPrice', 170, 141, 30, 'right', 20, WHITE, '60')
    sc.text(204, 147, "°C", 13, GRAY)
    return sc


def globalStats():
    sc = Screen('globalStats')
    sc.topbar("NETWORK")
    cards = [((4, 26, 158, 70), "DIFFICULTY", 'ui_lblDifficulty', '145T', WHITE),
             ((162, 26, 316, 70), "HASHRATE (EH/s)", 'ui_lblGlobalHash', '967', ORANGE),
             ((4, 74, 158, 118), "BLOCK HEIGHT", 'ui_lblBlock', '979567', WHITE),
             ((162, 74, 316, 118), "BLOCKS TO HALVING", 'ui_lblBlocksToHalving', '70433', WHITE)]
    for (x0, y0, x1, y1), cap, member, sample, color in cards:
        sc.card(x0, y0, x1, y1)
        sc.caption(x0 + 8, y0 + 5, cap)
        sc.label(member, x0 + 8, y0 + 19, 90, 'left', 20, color, sample)
    sc.label('ui_lblHalvingPercent', 254, 99, 54, 'right', 13, ORANGE, '34%')
    sc.card(4, 122, 316, 166)
    sc.caption(12, 127, "FEES (sat/vB)")
    for i, (cap, member, sample) in enumerate([("LOW", 'ui_lbllowFee', '1'), ("MEDIUM", 'ui_lblmedFee', '2'),
                                               ("HIGH", 'ui_lblhighFee', '5')]):
        x0 = 112 + 68 * i
        sc.caption(x0, 127, cap, 60, 'center')
        sc.label(member, x0, 141, 60, 'center', 20, WHITE, sample)
        sc.vline(x0 - 4, 128, 160)
    return sc


SCREENS = [initscreen2, splashscreen2, portalscreen, miningscreen2, settingsscreen, btcscreen, globalStats]

if __name__ == '__main__':
    FONT_DIR, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    problems, code = [], []
    sheet = Image.new('RGB', (2 * 330, 4 * 180), (60, 60, 60))
    for i, fn in enumerate(SCREENS):
        sc = fn()
        sc.background().save(os.path.join(out, sc.name + '.png'))
        pv = sc.preview().convert('RGB')
        pv.save(os.path.join(out, 'vorschau_' + sc.name + '.png'))
        sheet.paste(pv, ((i % 2) * 330 + 5, (i // 2) * 180 + 5))
        problems += sc.check()
        code.append(sc.c_code())
    sheet.save(os.path.join(out, 'vorschau_alle.png'))
    open(os.path.join(out, 'osm_layout.inc'), 'w').write(
        '// generated by Converter Tool/make_osm_theme.py, do not edit\n' + '\n\n'.join(code) + '\n')
    print('\n'.join(problems) if problems else 'Breiten ok')
