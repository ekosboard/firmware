#!/bin/sh
# Host tests of the simple_date widget (design SPEC 8.5): the model (class of a box, layouts, texts, the clock test), the real
# widget/simple_date.c on the real LVGL 9.2.2 with the real fonts (both classes, with and without data, the widest texts, the transitions of
# a living widget, the life cycle, the memory), the real template and instance loaders on the real template (the update schedule did not
# move), and the pixels against the images of the design.
# From anywhere: sh run-simple-date.sh [out-dir]. Needs gcc; python3 for the comparison with the images. LVGL is compiled once into $TMPDIR
# (a minute), then reused (the cache of run-json-widget.sh and run-battery-display.sh). LVGL_DIR=<lvgl__lvgl> when the component is not in
# managed_components.
#   EKOS_DESIGN  the folder of the design images simple_date_*.png and ctx_simple_date.png (default ~/ekos-recovery/simple-date/design). Without
#                it the pixel comparison is skipped (said on the output); every other check runs.
#   out-dir      when given: every state is written there as <name>.pbm and .png (x2), the comparison pictures in out-dir/compare, and the
#                images for the documentation (real size, 1 bit, frame included) in out-dir/docs: simple_date.png (250x200, Thursday 03)
#                and simple_date_s.png (170x170).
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
design=${EKOS_DESIGN:-$HOME/ekos-recovery/simple-date/design}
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
tmp=$(mktemp -d "${TMPDIR:-/tmp}/simple_date.XXXXXX")
trap 'rm -rf "${tmp:?}"' EXIT
san="-fsanitize=address,undefined -fno-sanitize-recover=undefined"
status=0

# 1. the model: pure C
${CC:-gcc} -std=gnu11 -Wall -Wextra -O1 -g $san -I"$comp/include" \
    "$here/test_simple_date_model.c" "$comp/widget_utils/simple_date_model.c" -o "$tmp/model"
"$tmp/model" || status=1

# 2. the widget on the real LVGL, with the real fonts
fonts=""
for px in 24 28 96 128; do fonts="$fonts $comp/../UI/font/font_C/roboto_bold_$px.c"; done
${CC:-gcc} -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -g $san -DLV_CONF_INCLUDE_SIMPLE \
    -I"$here/render-simple-date/shim" -I"$here/lvgl_real" -I"$lv" -I"$lv/src" -I"$comp/include" -I"$comp/../UI/include" \
    "$here/render-simple-date/harness.c" "$comp/widget/simple_date.c" "$comp/widget_utils/simple_date_model.c" \
    "$comp/widget_utils/widget_frame.c" $fonts "$cache/lvgl.a" -lm -o "$tmp/harness"
renders=${out:-$tmp/renders}
mkdir -p "$renders"
"$tmp/harness" "$renders" || status=1

# 3. the pixels against the images of the design
if command -v python3 >/dev/null && [ -d "$design" ]; then
    python3 -I "$here/render-simple-date/compare.py" "$renders" "$design" "${out:-$tmp}/compare" ${out:+"$out/docs"} || status=1
else
    echo "pixel comparison SKIPPED: no python3, or no design images in $design (set EKOS_DESIGN)"
fi
if [ -n "$out" ] && command -v python3 >/dev/null; then
    python3 -I "$here/render-json-value/pbm2png.py" "$out"/*.pbm
fi

# 4. the template and the instances: the real loaders on the real template file, the file system replaced by strings
if [ -f "$cj/cJSON.c" ]; then
    ${CC:-gcc} -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -g $san -DLV_CONF_INCLUDE_SIMPLE \
        -I"$here/render-simple-date/shim-template" -I"$here/lvgl_real" -I"$lv" -I"$lv/src" -I"$cj" -I"$comp/include" \
        -I"$comp/../filesystem_interface/include" \
        "$here/test_simple_date_template.c" "$comp/widget_utils/widget_template_loader.c" "$comp/widget_utils/widget_json.c" \
        "$comp/widget_schedule.c" "$comp/widget_utils/widget_align.c" "$comp/widget_utils/widget_config_list.c" \
        "$comp/widget_utils/widget_template_interval.c" "$comp/widget_utils/simple_date_model.c" "$cj/cJSON.c" -lm -o "$tmp/template"
    "$tmp/template" "$comp/../../littlefs/template" || status=1
    python3 -I "$here/render-simple-date/check_template.py" "$comp/../../littlefs/template" "$comp/../../../api/schema/widget-template.schema.json" || status=1
else
    echo "template test SKIPPED: cJSON not found"
fi
exit $status
