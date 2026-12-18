#!/bin/sh
# Host test and render of the real widget/json_value.c on the real LVGL 9.2.2 (managed component of the tree) with the real fonts,
# the path reader (on the cJSON of the managed components), the logic and the frame, and a scripted network (render-json-value/harness.c). Checks the requests (count,
# headers), the text of each row, the return value, the log (no address, token or value in it), and, with an out-dir, writes
# the box of each scenario as <name>.pbm (and <name>.png when python3 is there) for a look. Under ASan and UBSan.
# From anywhere: sh run-json-widget.sh [out-dir]. LVGL is compiled once into $TMPDIR (a minute), then reused.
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
cj=$comp/../../managed_components/espressif__cjson/cJSON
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
tmp=$(mktemp -d "${TMPDIR:-/tmp}/json_widget.XXXXXX")
trap 'rm -rf "${tmp:?}"' EXIT
fonts=""
for px in 14 16 18 22 24 28 32 48 64; do
    fonts="$fonts $comp/../UI/font/font_C/roboto_reg_$px.c $comp/../UI/font/font_C/roboto_bold_$px.c"
done
fonts="$fonts $comp/../UI/font/font_C/roboto_bold_96.c $comp/../UI/font/font_C/roboto_bold_128.c"
for px in 16 18 22 24 28 32 48; do
    fonts="$fonts $comp/../UI/font/font_icons/symbol_nerdfont_$px.c"
done
${CC:-gcc} -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -DLV_CONF_INCLUDE_SIMPLE -I"$here/render-json-value/shim" -I"$here/lvgl_real" -I"$lv" -I"$lv/src" -I"$comp/include" \
    -I"$comp/../UI/include" -I"$comp/../HTTPS_request/include" -I"$cj" \
    "$here/render-json-value/harness.c" "$comp/widget/json_value.c" "$comp/widget_utils/json_path.c" \
    "$cj/cJSON.c" "$comp/widget_utils/json_value_logic.c" "$comp/widget_utils/widget_frame.c" "$comp/widget_utils/widget_config_list.c" \
    "$comp/../HTTPS_request/https_url.c" $fonts "$cache/lvgl.a" -lm -o "$tmp/harness"
status=0
"$tmp/harness" ${out:+"$out"} || status=$?
if [ -n "$out" ] && command -v python3 >/dev/null; then
    python3 -I "$here/render-json-value/pbm2png.py" "$out"/*.pbm
fi
exit $status
