#!/bin/sh
# Host test and render of the week view of the calendar widgets on the real LVGL 9.2.2 (managed component of the tree) with the
# real fonts (render-calendar-week/harness.c): the real google_calendar widget and the shared update cycle, the real layout and
# drawing, a scripted network and clock. It checks the requests, the events that reach the screen, the objects, the states and the
# log, writes the box of each scenario (with an out-dir), compares each render with the design image of the same name
# (render-calendar-week/design/, the mockups of the week view: prints the share of the ink that is the same) and compares the render
# with the golden file (render-calendar-week/golden.txt: any change of the drawing fails; UPDATE=1 rewrites it after a change that is wanted).
# Under ASan and UBSan. From anywhere: sh run-week-render.sh [out-dir]. LVGL is compiled once into $TMPDIR (a minute), then reused.
# LVGL_DIR=<lvgl__lvgl> when the component is not in managed_components. python3 (stdlib only) reads the PNG design images; without it the
# comparison with the design is skipped and only the golden file is checked.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
lv=${LVGL_DIR:-$comp/../../managed_components/lvgl__lvgl}
[ -f "$lv/lvgl.h" ] || lv=$HOME/ekos-firmware/src/managed_components/lvgl__lvgl
if [ ! -f "$lv/lvgl.h" ]; then
    echo "LVGL sources not found (build once, or set LVGL_DIR)" >&2
    exit 2
fi
ical=$comp/../ical
caldav=$comp/../caldav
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
tmp=$(mktemp -d "${TMPDIR:-/tmp}/calendar_week.XXXXXX")
trap 'rm -rf "${tmp:?}"' EXIT
fonts=""
for px in 14 16 18 22 24 28; do
    fonts="$fonts $comp/../UI/font/font_C/roboto_reg_$px.c $comp/../UI/font/font_C/roboto_bold_$px.c"
done
${CC:-gcc} -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -DLV_CONF_INCLUDE_SIMPLE -I"$here/render-calendar-week/shim" -I"$here/lvgl_real" -I"$lv" -I"$lv/src" -I"$comp/include" -I"$comp/../filesystem_interface/include" \
    -I"$comp/../UI/include" -I"$comp/../HTTPS_request/include" -I"$ical/include" -I"$caldav/include" \
    "$here/render-calendar-week/harness.c" "$comp/widget/google_calendar.c" \
    "$comp/widget_utils/calendar_events.c" "$comp/widget_utils/calendar_feed.c" "$comp/widget_utils/calendar_view.c" \
    "$comp/widget_utils/calendar_week_layout.c" "$comp/widget_utils/calendar_week.c" \
    "$comp/widget_utils/widget_frame.c" "$comp/widget_utils/widget_config_list.c" \
    "$ical/ical.c" "$ical/ical_rrule.c" "$ical/ical_zone.c" $fonts "$cache/lvgl.a" -lm -Wl,--wrap=time "$comp/../filesystem_interface/time_format.c" -o "$tmp/harness"
args=""
[ -z "$out" ] || args="-o $out"
if command -v python3 >/dev/null; then
    python3 -I "$here/render-calendar-week/png2pbm.py" "$tmp/design" "$here"/render-calendar-week/design/*.png
    args="$args -d $tmp/design"
fi
if [ "${UPDATE:-0}" = 1 ]; then
    args="$args -g $here/render-calendar-week/golden.txt -u"
elif [ -f "$here/render-calendar-week/golden.txt" ]; then
    args="$args -g $here/render-calendar-week/golden.txt"
fi
status=0
# shellcheck disable=SC2086
"$tmp/harness" $args || status=$?
exit $status
