#!/bin/sh
# Generates the fonts of the display from fonts/src (Albert Sans: OFL, Lucide icons: ISC,
# lucide.ttf without its GSUB/GPOS/GDEF tables, which the converter cannot read).
#   LV_FONT_CONV="node .../lv_font_conv.js" ./make_fonts.sh
set -e
cd "$(dirname "$0")"
C="${LV_FONT_CONV:-npx lv_font_conv@1.5.3}"
TEXT="0x20-0x7E,0xB0,0xB7,0x2026"
f() { # name size font range
    $C --font "src/$3" --range "$4" --size "$2" --bpp 4 --format lvgl --no-compress --lv-include lvgl.h -o "osm_$1.c"
}
f text11 11 AlbertSans_600SemiBold.ttf "$TEXT"
f text13 13 AlbertSans_600SemiBold.ttf "$TEXT"
f text16 16 AlbertSans_700Bold.ttf "$TEXT"
f text20 20 AlbertSans_700Bold.ttf "$TEXT"
f text28 28 AlbertSans_700Bold.ttf "$TEXT"
f num40 40 AlbertSans_700Bold.ttf "0x20-0x7E"
f num96 96 AlbertSans_700Bold.ttf "0x2D-0x2E,0x30-0x3A"
ICONS="0xe186,0xe379,0xe1b4,0xe1bf,0xe373,0xe0e8,0xe087,0xe193,0xe12e,0xe140,0xe0a9,0xe061,0xe1ae,0xe163,0xe2c5,0xe05b,0xe102,0xe296,0xe0d2,0xe529,0xe038,0xe06c,0xe5c6"
f icon14 14 lucide.ttf "$ICONS"
f icon40 40 lucide.ttf "0xe193,0xe12e,0xe140"
