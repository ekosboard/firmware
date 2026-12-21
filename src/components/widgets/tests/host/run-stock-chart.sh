#!/bin/sh
# Host tests of the stock_chart widget (design SPEC 8.7): the model (class of a box, layouts, texts, the curve scaled into the chart, the
# hatching), the source (the AlphaVantage parser and request, a failed update never writes a half-filled series), the real
# widget/stock_chart.c on the real LVGL 9.2.2 with the real fonts and the real source on a scripted network (every class and state, the
# failed updates, the transitions of a living widget, the fonts, the memory), the template, and the pixels against the images of the design.
# From anywhere: sh run-stock-chart.sh [out-dir]. Needs gcc; python3 for the comparison with the images. LVGL is compiled once into
# $TMPDIR (a minute), then reused (the cache of run-battery-display.sh and run-frame.sh). LVGL_DIR=<lvgl__lvgl> when the component is not
# in managed_components.
#   EKOS_DESIGN  the folder of the design images stock_chart_*.png (default ~/ekos-recovery/stock-chart/design/images). Without it the
#                pixel comparison is skipped (said on the output); every other check runs.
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
if [ ! -f "$cj/cJSON.c" ]; then
    echo "cJSON sources not found (build once)" >&2
    exit 2
fi
design=${EKOS_DESIGN:-$HOME/ekos-recovery/stock-chart/design/images}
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
tmp=$(mktemp -d "${TMPDIR:-/tmp}/stock_chart.XXXXXX")
trap 'rm -rf "${tmp:?}"' EXIT
san="-fsanitize=address,undefined -fno-sanitize-recover=undefined"
status=0

# 1. the model: pure C
${CC:-gcc} -std=gnu11 -Wall -Wextra -O1 -g $san -I"$comp/include" "$here/test_stock_chart_model.c" "$comp/widget_utils/stock_chart_model.c" \
    -o "$tmp/model" -lm
"$tmp/model" || status=1

# 2. the source: the real parser on the real cJSON, the network replaced by a script
${CC:-gcc} -std=gnu11 -Wall -Wextra -O1 -g $san -I"$here/render-stock-chart/shim" -I"$cj" -I"$comp/include" \
    "$here/test_stock_chart_source.c" "$comp/widget_utils/stock_chart_source.c" "$cj/cJSON.c" -o "$tmp/source" -lm
"$tmp/source" || status=1

# 3. the widget on the real LVGL, with the real fonts, the real source and model, the network replaced by a script
fonts=""
for px in 22 28 32 48; do fonts="$fonts $comp/../UI/font/font_C/roboto_bold_$px.c"; done
for px in 16 18; do fonts="$fonts $comp/../UI/font/font_C/roboto_reg_$px.c"; done
for px in 24 32; do fonts="$fonts $comp/../UI/font/font_icons/symbol_nerdfont_$px.c"; done
${CC:-gcc} -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -g $san -DLV_CONF_INCLUDE_SIMPLE \
    -I"$here/render-stock-chart/shim" -I"$here/render-stock-chart" -I"$here/lvgl_real" -I"$lv" -I"$lv/src" -I"$cj" -I"$comp/include" -I"$comp/../UI/include" \
    "$here/render-stock-chart/harness.c" "$comp/widget/stock_chart.c" "$comp/widget_utils/stock_chart_model.c" \
    "$comp/widget_utils/stock_chart_source.c" "$comp/widget_utils/widget_frame.c" "$comp/widget_utils/widget_config_list.c" \
    "$cj/cJSON.c" $fonts "$cache/lvgl.a" -lm -o "$tmp/harness"
renders=${out:-$tmp/renders}
mkdir -p "$renders"
"$tmp/harness" "$renders" || status=1

# 4. the pixels against the images of the design
if command -v python3 >/dev/null && [ -d "$design" ]; then
    python3 -I "$here/render-stock-chart/compare.py" "$renders" "$design" "${out:-$tmp}/compare" || status=1
else
    echo "pixel comparison SKIPPED: no python3, or no design images in $design (set EKOS_DESIGN)"
fi
if [ -n "$out" ] && command -v python3 >/dev/null; then
    python3 -I "$here/render-json-value/pbm2png.py" "$out"/*.pbm
fi

# 5. the template: the schema, the keys the instances already hold, the words of the description
if command -v python3 >/dev/null; then
    python3 -I "$here/render-stock-chart/check_template.py" "$comp/../../littlefs/template" "$comp/../../../api/schema/widget-template.schema.json" || status=1
fi
exit $status
