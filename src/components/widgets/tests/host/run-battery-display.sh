#!/bin/sh
# Host tests of the battery_display widget (design SPEC 8.6): the model (class of a box, layouts, glyph thresholds, texts), the real
# widget/battery_display.c on the real LVGL 9.2.2 with the real fonts (every class, variant and state, the transitions of a living
# widget, the memory), the real template and instance loaders (what an instance of an older firmware becomes), and the pixels
# against the images of the design.
# From anywhere: sh run-battery-display.sh [out-dir]. Needs gcc; python3 for the comparison with the images. LVGL is compiled once into
# $TMPDIR (a minute), then reused (the cache of run-json-widget.sh). LVGL_DIR=<lvgl__lvgl> when the component is not in managed_components.
#   EKOS_DESIGN  the folder of the design images battery_display_*.png (default ~/ekos-recovery/battery-display/design/images). Without it
#                the pixel comparison is skipped (said on the output); every other check runs.
# Exit status 0 = every check passed.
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
[ -f "$cj/cJSON.c" ] || cj=$HOME/ekos-firmware/src/managed_components/espressif__cjson/cJSON
design=${EKOS_DESIGN:-$HOME/ekos-recovery/battery-display/design/images}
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
tmp=$(mktemp -d "${TMPDIR:-/tmp}/battery_display.XXXXXX")
trap 'rm -rf "${tmp:?}"' EXIT
san="-fsanitize=address,undefined -fno-sanitize-recover=undefined"
status=0

# 1. the model: pure C
${CC:-gcc} -std=gnu11 -Wall -Wextra -O1 -g $san -I"$comp/include" -I"$comp/../UI/include" -I"$comp/../filesystem_interface/include" \
    "$here/test_battery_display_model.c" "$comp/widget_utils/battery_display_model.c" "$comp/widget_utils/side_bar_model.c" \
    "$comp/../filesystem_interface/time_format.c" -o "$tmp/model" -lm
"$tmp/model" || status=1

# 2. the widget on the real LVGL, with the real fonts
fonts=""
for px in 24 32 64; do fonts="$fonts $comp/../UI/font/font_C/roboto_bold_$px.c"; done
for px in 22 24; do fonts="$fonts $comp/../UI/font/font_C/roboto_reg_$px.c"; done
for px in 24 32 48; do fonts="$fonts $comp/../UI/font/font_icons/symbol_nerdfont_$px.c"; done
${CC:-gcc} -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -g $san -DLV_CONF_INCLUDE_SIMPLE \
    -I"$here/render-battery-display/shim" -I"$here/lvgl_real" -I"$lv" -I"$lv/src" -I"$comp/include" -I"$comp/../UI/include" \
    -I"$comp/../data_providers/include" -I"$comp/../filesystem_interface/include" \
    "$here/render-battery-display/harness.c" "$comp/widget/battery_display.c" "$comp/widget_utils/battery_display_model.c" \
    "$comp/widget_utils/side_bar_model.c" "$comp/../filesystem_interface/time_format.c" "$comp/widget_utils/widget_frame.c" \
    "$comp/widget_utils/widget_config_list.c" $fonts "$cache/lvgl.a" -lm -o "$tmp/harness"
renders=${out:-$tmp/renders}
mkdir -p "$renders"
"$tmp/harness" "$renders" || status=1

# 3. the pixels against the images of the design
if command -v python3 >/dev/null && [ -d "$design" ]; then
    python3 -I "$here/render-battery-display/compare.py" "$renders" "$design" "${out:-$tmp}/compare" || status=1
else
    echo "pixel comparison SKIPPED: no python3, or no design images in $design (set EKOS_DESIGN)"
fi
if [ -n "$out" ] && command -v python3 >/dev/null; then
    python3 -I "$here/render-json-value/pbm2png.py" "$out"/*.pbm
fi

# 4. the template and the instances: the real loaders on the real template file, the file system replaced by strings
if [ -f "$cj/cJSON.c" ]; then
    ${CC:-gcc} -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -g $san -DLV_CONF_INCLUDE_SIMPLE \
        -I"$here/render-battery-display/shim-template" -I"$here/lvgl_real" -I"$lv" -I"$lv/src" -I"$cj" -I"$comp/include" \
        -I"$comp/../filesystem_interface/include" \
        "$here/test_battery_display_template.c" "$comp/widget_utils/widget_template_loader.c" "$comp/widget_utils/widget_json.c" \
        "$comp/widget_schedule.c" "$comp/widget_utils/widget_align.c" "$comp/widget_utils/widget_config_list.c" \
        "$comp/widget_utils/widget_template_interval.c" "$comp/widget_utils/battery_display_model.c" "$comp/widget_utils/side_bar_model.c" \
        "$comp/../filesystem_interface/time_format.c" "$cj/cJSON.c" -lm -o "$tmp/template"
    "$tmp/template" "$comp/../../littlefs/template" || status=1
    python3 -I "$here/render-battery-display/check_template.py" "$comp/../../littlefs/template" "$comp/../../../api/schema/widget-template.schema.json" || status=1
else
    echo "template test SKIPPED: cJSON not found"
fi
exit $status
