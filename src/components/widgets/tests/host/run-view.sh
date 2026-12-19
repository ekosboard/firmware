#!/bin/sh
# Host test of the shared drawing of the calendar widgets (calendar_view.c): the calls it makes to LVGL are compared,
# on the same events, with those of the drawing apple_calendar had before it was moved (a frozen copy of that file
# is in reference/, with the headers it was built against: reference/include/, frozen too, since apple_calendar_t and the
# CalDAV types are gone). LVGL is a recording stub (lvgl_stub/, stub_lvgl.c). From anywhere: sh run-view.sh
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
out=${TMPDIR:-/tmp}/test_calendar_view.$$
trap 'rm -f "$out"' EXIT
${CC:-gcc} -std=gnu11 -Wall -Wextra -Wno-unused-function -Wno-unused-variable -O1 -g -fsanitize=address,undefined \
    -I"$here/lvgl_stub" -I"$here/reference/include" -I"$here" -I"$comp/include" -I"$comp/../filesystem_interface/include" \
    "$here/test_calendar_view.c" "$here/stub_lvgl.c" "$comp/widget_utils/calendar_view.c" "$comp/../filesystem_interface/time_format.c" -o "$out"
"$out"
