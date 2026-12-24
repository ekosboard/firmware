#!/bin/sh
# Host test of the placement of the week view of the calendar widgets (calendar_week_layout.c): pure C, a fake text measure,
# ASan and UBSan. From anywhere: sh run-week-layout.sh. The zone tests use Europe/Brussels (needs the tz database of the host).
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
out=${TMPDIR:-/tmp}/test_calendar_week_layout.$$
trap 'rm -f "$out"' EXIT
${CC:-gcc} -std=gnu11 -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -I"$comp/include" -I"$comp/../filesystem_interface/include" \
    "$here/test_calendar_week_layout.c" "$comp/widget_utils/calendar_week_layout.c" "$comp/../filesystem_interface/time_format.c" -o "$out"
"$out"
