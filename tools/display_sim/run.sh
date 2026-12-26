#!/bin/sh
# The display pages as pictures (PPM), without a device:
#   tools/display_sim/run.sh <output dir>        every page
#   tools/display_sim/run.sh <output dir> film   the animations, a picture every 60 ms
# Needs a C/C++ compiler and managed_components/lvgl__lvgl (created by the first idf.py build).
set -e
OUT="$1"
cd "$(dirname "$0")/../.."
mkdir -p "$OUT"
BUILD="${DISPLAY_SIM_BUILD:-build/display-sim}"
mkdir -p "$BUILD"
LVGL=managed_components/lvgl__lvgl
OSM=main/displays/osm
# LVGL memory: 32 KB on the device, pointers are twice as big here
FLAGS="-O2 -g -DLV_CONF_SKIP -DLV_LVGL_H_INCLUDE_SIMPLE -DLV_COLOR_DEPTH=16 -DLV_COLOR_16_SWAP=1 -DLV_MEM_SIZE=49152 -I$LVGL -I$OSM"
if [ ! -f "$BUILD/liblvgl.a" ]; then
    find "$LVGL/src" -name '*.c' > "$BUILD/files.txt"
    FLAGS="$FLAGS" BUILD="$BUILD" xargs -P 8 -I{} sh -c '${CC:-clang} $FLAGS -w -c "{}" -o "$BUILD/lv_$(echo "{}" | tr "/" "_").o"' < "$BUILD/files.txt"
    ar rcs "$BUILD/liblvgl.a" "$BUILD"/lv_*.o
fi
for f in $OSM/fonts/*.c $OSM/images/*.c; do
    o="$BUILD/img_$(basename "$f").o"
    [ "$o" -nt "$f" ] || ${CC:-clang} $FLAGS -w -c "$f" -o "$o"
done
${CXX:-clang++} -std=c++17 $FLAGS -isystem "$LVGL" -Wall -Wextra -Wno-missing-field-initializers \
    -fsanitize=address,undefined tools/display_sim/main.cpp $OSM/osm_ui.cpp $OSM/osm_paint.cpp "$BUILD"/img_*.o \
    "$BUILD/liblvgl.a" -lm -o "$BUILD/display_sim"
"$BUILD/display_sim" "$OUT" "$2"
echo "ok: $OUT"
