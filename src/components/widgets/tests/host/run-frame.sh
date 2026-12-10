#!/bin/sh
# Host test of widget_frame.c (the frame of the widgets) on the REAL LVGL 9.2.2 of the managed component, drawing into an
# I1 display like the panel: the rule of the threshold, the pixels of the frame, that it takes no room from the content
# area, that it comes and goes with the size. LVGL is compiled once into $TMPDIR (a minute), then reused.
# From anywhere: sh run-frame.sh      (LVGL_DIR=<lvgl__lvgl> if the component is not in managed_components)
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
lv=${LVGL_DIR:-$comp/../../managed_components/lvgl__lvgl}
if [ ! -f "$lv/lvgl.h" ]; then
    echo "LVGL sources not found in $lv (build once, or set LVGL_DIR)" >&2
    exit 2
fi
cache=${TMPDIR:-/tmp}/ekos_lvgl_frame_$(echo "$lv" | md5sum | cut -c1-8)
cflags="-std=gnu11 -O1 -g0 -w -DLV_CONF_INCLUDE_SIMPLE -I$here/lvgl_real -I$lv -I$lv/src"
if [ ! -f "$cache/lvgl.a" ]; then
    mkdir -p "$cache"
    find "$lv/src" -name '*.c' | xargs -P "$(nproc)" -I{} sh -c 'gcc '"$cflags"' -c {} -o '"$cache"'/$(echo {} | md5sum | cut -c1-12).o'
    ar rcs "$cache/lvgl.a" "$cache"/*.o
    rm -f "$cache"/*.o
fi
out=${TMPDIR:-/tmp}/test_widget_frame.$$
trap 'rm -f "$out"' EXIT
${CC:-gcc} -std=gnu11 -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -DLV_CONF_INCLUDE_SIMPLE -I"$here/lvgl_real" -I"$lv" -I"$lv/src" -I"$comp/include" \
    "$here/test_widget_frame.c" "$comp/widget_utils/widget_frame.c" "$cache/lvgl.a" -lm -o "$out"
"$out" "$@"
