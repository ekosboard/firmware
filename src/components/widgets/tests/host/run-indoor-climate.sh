#!/bin/sh
# Host test and render of the real widget/indoor_climate.c on the real LVGL 9.2.2 (managed component of the tree) with the real fonts,
# climate_model.c, air_quality.c and widget_frame.c and a scripted sensor (render-indoor-climate/harness.c): the `units` setting
# (absent, metric, imperial, unknown), and the layout of the widget at the three classes and a few sizes between, in metric and in
# imperial (the ink of every object stays inside the box and nothing touches that did not touch in metric). With an out-dir, each
# case is written as <size>_<reading>_<units>.pbm (and .png when python3 is there). Under ASan and UBSan.
# From anywhere: sh run-indoor-climate.sh [out-dir]. LVGL is compiled once into $TMPDIR (a minute), then reused.
# LVGL_DIR=<lvgl__lvgl> when the component is not in managed_components.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
lv=${LVGL_DIR:-$comp/../../managed_components/lvgl__lvgl}
[ -f "$lv/lvgl.h" ] || lv=$HOME/ekos-firmware/src/managed_components/lvgl__lvgl
if [ ! -f "$lv/lvgl.h" ]; then
    echo "LVGL sources not found (build once, or set LVGL_DIR)" >&2
    exit 2
fi
cache=${TMPDIR:-/tmp}/ekos_lvgl_frame_$(echo "$lv" | md5sum | cut -c1-8)
lcflags="-std=gnu11 -O1 -g0 -w -DLV_CONF_INCLUDE_SIMPLE -I$here/lvgl_real -I$lv -I$lv/src"
if [ ! -f "$cache/lvgl.a" ]; then
    mkdir -p "$cache"
    find "$lv/src" -name '*.c' | xargs -P "$(nproc)" -I{} sh -c 'gcc '"$lcflags"' -c {} -o '"$cache"'/$(echo {} | md5sum | cut -c1-12).o'
    ar rcs "$cache/lvgl.a" "$cache"/*.o
    find "${cache:?}" -maxdepth 1 -name '*.o' -delete
fi
out=${1:-}
[ -z "$out" ] || mkdir -p "$out"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/indoor_climate.XXXXXX")
trap 'rm -rf "${tmp:?}"' EXIT
fonts=""
for px in 18 22 28 48 64; do
    fonts="$fonts $comp/../UI/font/font_C/roboto_reg_$px.c $comp/../UI/font/font_C/roboto_bold_$px.c"
done
fonts="$fonts $comp/../UI/font/font_C/roboto_bold_96.c $comp/../UI/font/font_C/roboto_reg_96.c $comp/../UI/font/font_icons/symbol_nerdfont_22.c"
${CC:-gcc} -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -DLV_CONF_INCLUDE_SIMPLE -I"$here/render-indoor-climate/shim" -I"$here/lvgl_real" -I"$lv" -I"$lv/src" -I"$comp/include" \
    -I"$comp/../UI/include" -I"$comp/../data_providers/include" \
    "$here/render-indoor-climate/harness.c" "$comp/widget/indoor_climate.c" "$comp/widget_utils/climate_model.c" \
    "$comp/widget_utils/air_quality.c" "$comp/widget_utils/widget_frame.c" "$comp/widget_utils/widget_config_list.c" \
    $fonts "$cache/lvgl.a" -lm -o "$tmp/harness"
status=0
"$tmp/harness" ${out:+"$out"} || status=$?
if [ -n "$out" ] && command -v python3 >/dev/null; then
    python3 -I "$here/render-json-value/pbm2png.py" "$out"/*.pbm
fi
exit $status
