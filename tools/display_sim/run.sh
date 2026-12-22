#!/bin/sh
# Display screens as pictures (PPM), without a device:
#   tools/display_sim/run.sh <output dir> [file with 184 hashrates in GH/s]
# Needs a C/C++ compiler and managed_components/lvgl__lvgl (created by the first idf.py build).
set -e
OUT="$1"
SPARK="$2"
cd "$(dirname "$0")/../.."
mkdir -p "$OUT"
BUILD="${DISPLAY_SIM_BUILD:-build-display-sim}"
mkdir -p "$BUILD"
LVGL=managed_components/lvgl__lvgl
FLAGS="-O1 -g -DLV_CONF_SKIP -DLV_LVGL_H_INCLUDE_SIMPLE -DLV_COLOR_DEPTH=16 -DLV_COLOR_16_SWAP=1 -DLV_MEM_CUSTOM=1 -I$LVGL -Imain/displays"
if [ ! -f "$BUILD/liblvgl.a" ]; then
    find "$LVGL/src" -name '*.c' > "$BUILD/files.txt"
    FLAGS="$FLAGS" BUILD="$BUILD" xargs -P 8 -I{} sh -c '${CC:-clang} $FLAGS -w -c "{}" -o "$BUILD/lv_$(echo "{}" | tr "/" "_").o"' < "$BUILD/files.txt"
    ar rcs "$BUILD/liblvgl.a" "$BUILD"/lv_*.o
fi
for f in main/displays/images/fonts_osm/*.c main/displays/images/osm_logo.c; do
    ${CC:-clang} $FLAGS -w -c "$f" -o "$BUILD/img_$(basename "$f").o"
done
${CXX:-clang++} -std=c++17 $FLAGS -isystem "$LVGL" -Wall -Wextra -Wno-missing-field-initializers -Wno-deprecated-enum-enum-conversion \
    -fsanitize=address,undefined tools/display_sim/main.cpp main/displays/osm_screens.cpp "$BUILD"/img_*.o \
    "$BUILD/liblvgl.a" -lm -o "$BUILD/display_sim"
"$BUILD/display_sim" "$OUT" $SPARK
echo "ok: $OUT"
