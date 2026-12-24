#!/bin/sh
# Host tests of the clock widget (the date in a header, a 2 px rule, then the time; the setting "show_date"): the model (class of a box,
# settings, texts, positions), the real widget/clock.c on the real LVGL 9.2.2 with the real fonts (every class, date shown and hidden,
# 24 h, 12 h and no time, paper and block, the widest texts, the transitions of a living widget, the life cycle, the memory), and the
# real template and instance loaders on the real template (what becomes of a widget a board already holds).
# From anywhere: sh run-clock.sh [out-dir]. Needs gcc; python3 for the schema and the PNG. LVGL is compiled once into $TMPDIR (a minute),
# then reused (the cache of the other render tests). LVGL_DIR=<lvgl__lvgl> when the component is not in managed_components.
#   out-dir   when given: every state is written there as <class>_<date|nodate>_<24h|12h|nodata>_<style>.pbm and .png (x2).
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
tmp=$(mktemp -d "${TMPDIR:-/tmp}/clock.XXXXXX")
trap 'rm -rf "${tmp:?}"' EXIT
san="-fsanitize=address,undefined -fno-sanitize-recover=undefined"
status=0

# 1. the model: pure C
${CC:-gcc} -std=gnu11 -Wall -Wextra -O1 -g $san -I"$comp/include" -I"$comp/../filesystem_interface/include" \
    "$here/test_clock_model.c" "$comp/widget_utils/clock_model.c" "$comp/../filesystem_interface/time_format.c" -o "$tmp/model"
"$tmp/model" || status=1

# 2. the widget on the real LVGL, with the real fonts
fonts=""
for f in roboto_bold_18 roboto_bold_22 roboto_reg_22 roboto_bold_24 roboto_reg_24 roboto_reg_28 roboto_bold_32 roboto_bold_48 \
         roboto_bold_64 roboto_bold_96 roboto_bold_128; do
    fonts="$fonts $comp/../UI/font/font_C/$f.c"
done
${CC:-gcc} -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-unused-variable -O1 -g $san -DLV_CONF_INCLUDE_SIMPLE \
    -I"$here/render-clock/shim" -I"$here/lvgl_real" -I"$lv" -I"$lv/src" -I"$comp/include" -I"$comp/../UI/include" \
    -I"$comp/../filesystem_interface/include" \
    "$here/render-clock/harness.c" "$comp/widget/clock.c" "$comp/widget_utils/clock_model.c" "$comp/widget_utils/widget_frame.c" \
    "$comp/../filesystem_interface/time_format.c" $fonts "$cache/lvgl.a" -lm -o "$tmp/harness"
"$tmp/harness" $out || status=1
if [ -n "$out" ] && command -v python3 >/dev/null; then
    python3 -I "$here/render-json-value/pbm2png.py" "$out"/*.pbm
fi

# 3. the template and the instances: the real loaders on the real template file, the file system replaced by strings
if [ -f "$cj/cJSON.c" ]; then
    ${CC:-gcc} -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -g $san -DLV_CONF_INCLUDE_SIMPLE \
        -I"$here/render-clock/shim-template" -I"$here/render-simple-date/shim-template" -I"$here/lvgl_real" -I"$lv" -I"$lv/src" -I"$cj" \
        -I"$comp/include" -I"$comp/../filesystem_interface/include" \
        "$here/test_clock_template.c" "$comp/widget_utils/widget_template_loader.c" "$comp/widget_utils/widget_json.c" \
        "$comp/widget_schedule.c" "$comp/widget_utils/widget_align.c" "$comp/widget_utils/widget_config_list.c" \
        "$comp/widget_utils/widget_template_interval.c" "$comp/widget_utils/clock_model.c" "$comp/../filesystem_interface/time_format.c" \
        "$cj/cJSON.c" -lm -o "$tmp/template"
    "$tmp/template" "$comp/../../littlefs/template" || status=1
    python3 -I "$here/render-clock/check_template.py" "$comp/../../littlefs/template" "$comp/../../../api/schema/widget-template.schema.json" || status=1
else
    echo "template test SKIPPED: cJSON not found"
fi
exit $status
