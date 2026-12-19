#!/bin/sh
# Host test of the two calendar widgets as they are on the board (widget/google_calendar.c, widget/apple_calendar.c), with the
# shared update cycle (calendar_events.c), the ical and caldav components and the shared drawing (calendar_view.c), against a
# recording stub of LVGL (lvgl_stub/, stub_lvgl.c) and a stub of the network: the same calendar fetched as a feed and from a
# CalDAV account gives the same LVGL calls; the same situations give the same states; the cap; the request; the log.
# Under ASan and UBSan. From anywhere: sh run-widgets.sh. The calendars and the account are SYNTHETIC.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
ical=$comp/../ical
caldav=$comp/../caldav
out=${TMPDIR:-/tmp}/test_calendar_widgets.$$
trap 'rm -f "$out"' EXIT
${CC:-gcc} -std=gnu11 -Wall -Wextra -Wno-unused-function -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I"$here/lvgl_stub" -I"$here" -I"$comp/include" -I"$comp/../filesystem_interface/include" -I"$ical/include" -I"$caldav/include" -I"$caldav/tests/host" \
    "$here/test_calendar_widgets.c" "$here/stub_lvgl.c" "$here/stub_calendar_week.c" "$comp/widget_utils/calendar_week_layout.c" \
    "$comp/widget/google_calendar.c" "$comp/widget/apple_calendar.c" \
    "$comp/widget_utils/calendar_events.c" "$comp/widget_utils/calendar_feed.c" "$comp/widget_utils/calendar_view.c" \
    "$ical/ical.c" "$ical/ical_rrule.c" "$ical/ical_zone.c" "$caldav/caldav_multistatus.c" "$caldav/caldav_request.c" "$comp/../filesystem_interface/time_format.c" -o "$out"
"$out" "$ical/tests/host/fixtures"
