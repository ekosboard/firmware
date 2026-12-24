#!/bin/sh
# Width of the 12 h texts of the places that show a time of day (calendar list, side bar, week view, weather header) with the real Roboto
# fonts, against the room of each place (render-time/measure.c). The clock itself is checked by ../run-clock.sh, in 24 h and in 12 h.
# From anywhere: sh run.sh. LVGL is compiled once into $TMPDIR (shared with run-week-render.sh), LVGL_DIR=<lvgl__lvgl> when the component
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
cache=${TMPDIR:-/tmp}/ekos_lvgl_frame_$(echo "$lv" | md5sum | cut -c1-8)
lcflags="-std=gnu11 -O1 -g0 -w -DLV_CONF_INCLUDE_SIMPLE -I$here/../lvgl_real -I$lv -I$lv/src"
if [ ! -f "$cache/lvgl.a" ]; then
    mkdir -p "$cache"
    find "$lv/src" -name '*.c' | xargs -P "$(nproc)" -I{} sh -c 'gcc '"$lcflags"' -c {} -o '"$cache"'/$(echo {} | md5sum | cut -c1-12).o'
    ar rcs "$cache/lvgl.a" "$cache"/*.o
    find "${cache:?}" -maxdepth 1 -name '*.o' -delete
fi
tmp=$(mktemp -d "${TMPDIR:-/tmp}/time_widths.XXXXXX")
trap 'rm -rf "${tmp:?}"' EXIT
cflags="-std=gnu11 -Wall -Wextra -Wno-unused-parameter -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -DLV_CONF_INCLUDE_SIMPLE"
common="-I$here/shim -I$here/../lvgl_real -I$lv -I$lv/src -I$comp/../UI/include"
mfonts=""
for f in roboto_reg_16 roboto_reg_18 roboto_bold_14 roboto_bold_16 roboto_bold_18; do
    mfonts="$mfonts $comp/../UI/font/font_C/$f.c"
done
# shellcheck disable=SC2086
${CC:-gcc} $cflags $common -I"$comp/../filesystem_interface/include" "$here/measure.c" "$comp/../filesystem_interface/time_format.c" \
    $mfonts "$cache/lvgl.a" -lm -o "$tmp/measure"
"$tmp/measure"
