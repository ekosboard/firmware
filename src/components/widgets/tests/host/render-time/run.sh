#!/bin/sh
# Host render of the real clock (widget/clock.c) on the real LVGL 9.2.2 with the real fonts, in the three layout classes, in 24 h and in 12 h
# (render-time/harness.c). Two checks:
#   1. the 24 h render is IDENTICAL, pixel by pixel, to the one of the clock before the time format existed (clock.c, clock_model.c and
#      their headers of the commit given by BASELINE_REV, default d463328 = v1.1.0, read with git show): the setting must not move anything
#      for a user who never touches it;
#   2. in 12 h, every label stays inside the box (8 px clear at the right and at the bottom) and the labels do not overlap;
#   3. measure.c: the width of the 12 h texts of the other places (calendar list, side bar, week view, weather header) against their room.
# With an out-dir the boxes are kept as P4 PBM (1 = black): <format>_<class>_<time>_d<date>_<style>.pbm. python3 makes a contact sheet.
# From anywhere: sh run.sh [out-dir]. LVGL is compiled once into $TMPDIR (shared with run-week-render.sh), LVGL_DIR=<lvgl__lvgl> when the component
# is not in managed_components. Exit status 0 = every check passed.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../../..
lv=${LVGL_DIR:-$comp/../../managed_components/lvgl__lvgl}
[ -f "$lv/lvgl.h" ] || lv=$HOME/ekos-firmware/src/managed_components/lvgl__lvgl
if [ ! -f "$lv/lvgl.h" ]; then
    echo "LVGL sources not found (build once, or set LVGL_DIR)" >&2
    exit 2
fi
rev=${BASELINE_REV:-d463328}
cache=${TMPDIR:-/tmp}/ekos_lvgl_frame_$(echo "$lv" | md5sum | cut -c1-8)
lcflags="-std=gnu11 -O1 -g0 -w -DLV_CONF_INCLUDE_SIMPLE -I$here/../lvgl_real -I$lv -I$lv/src"
if [ ! -f "$cache/lvgl.a" ]; then
    mkdir -p "$cache"
    find "$lv/src" -name '*.c' | xargs -P "$(nproc)" -I{} sh -c 'gcc '"$lcflags"' -c {} -o '"$cache"'/$(echo {} | md5sum | cut -c1-12).o'
    ar rcs "$cache/lvgl.a" "$cache"/*.o
    find "${cache:?}" -maxdepth 1 -name '*.o' -delete
fi
tmp=$(mktemp -d "${TMPDIR:-/tmp}/clock_render.XXXXXX")
trap 'rm -rf "${tmp:?}"' EXIT
fonts=""
for f in roboto_bold_18 roboto_reg_22 roboto_reg_24 roboto_reg_28 roboto_bold_22 roboto_bold_24 roboto_bold_32 roboto_bold_48 roboto_bold_64 roboto_bold_96 roboto_bold_128; do
    fonts="$fonts $comp/../UI/font/font_C/$f.c"
done
cflags="-std=gnu11 -Wall -Wextra -Wno-unused-parameter -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -DLV_CONF_INCLUDE_SIMPLE"
common="-I$here/shim -I$here/../lvgl_real -I$lv -I$lv/src -I$comp/../UI/include"

# the clock of the commit before the time format
base=$tmp/baseline
mkdir -p "$base/widget"
repo=$(git -C "$here" rev-parse --show-toplevel)
prefix=$(git -C "$here" rev-parse --show-prefix)        # src/components/widgets/tests/host/render-time/
wd=${prefix%tests/host/render-time/}                    # src/components/widgets/
git -C "$repo" show "$rev:${wd}widget/clock.c" > "$base/clock.c"
git -C "$repo" show "$rev:${wd}widget_utils/clock_model.c" > "$base/clock_model.c"
git -C "$repo" show "$rev:${wd}include/clock_model.h" > "$base/clock_model.h"
git -C "$repo" show "$rev:${wd}include/widget/clock.h" > "$base/widget/clock.h"

mkdir -p "$tmp/new" "$tmp/old"
# shellcheck disable=SC2086
${CC:-gcc} $cflags $common -I"$comp/include" -I"$comp/../filesystem_interface/include" \
    "$here/harness.c" "$comp/widget/clock.c" "$comp/widget_utils/clock_model.c" "$comp/widget_utils/widget_frame.c" \
    "$comp/../filesystem_interface/time_format.c" $fonts "$cache/lvgl.a" -lm -o "$tmp/harness_new"
# shellcheck disable=SC2086
${CC:-gcc} $cflags -DBASELINE $common -I"$base" -I"$comp/include" \
    "$here/harness.c" "$base/clock.c" "$base/clock_model.c" "$comp/widget_utils/widget_frame.c" $fonts "$cache/lvgl.a" -lm -o "$tmp/harness_old"
"$tmp/harness_new" "$tmp/new"
"$tmp/harness_old" "$tmp/old" 24h-only

# the width of the 12 h texts with the real fonts, against the room of each place
mfonts=""
for f in roboto_reg_16 roboto_reg_18 roboto_bold_14 roboto_bold_16 roboto_bold_18; do
    mfonts="$mfonts $comp/../UI/font/font_C/$f.c"
done
# shellcheck disable=SC2086
${CC:-gcc} $cflags $common -I"$comp/../filesystem_interface/include" "$here/measure.c" "$comp/../filesystem_interface/time_format.c" \
    $mfonts "$cache/lvgl.a" -lm -o "$tmp/measure"
status=0
"$tmp/measure" || status=1
same=0
for f in "$tmp"/old/24h_*.pbm; do
    n=$(basename "$f")
    if cmp -s "$f" "$tmp/new/$n"; then same=$((same + 1)); else echo "24 h render differs from $rev: $n"; status=1; fi
done
echo "24 h: $same renders identical to $rev (pixel by pixel)"
if [ -n "${1:-}" ]; then
    mkdir -p "$1"
    cp "$tmp"/new/*.pbm "$1"/
fi
exit $status
