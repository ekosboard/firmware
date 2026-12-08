#!/bin/sh
# Host test of calendar_feed.c (settings, address, states of the calendar widgets that read a feed). From anywhere: sh run-feed.sh
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
out=${TMPDIR:-/tmp}/test_calendar_feed.$$
trap 'rm -f "$out"' EXIT
${CC:-gcc} -std=gnu11 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I"$comp/include" -I"$comp/../ical/include" \
    "$here/test_calendar_feed.c" "$comp/widget_utils/calendar_feed.c" \
    "$comp/../ical/ical.c" "$comp/../ical/ical_rrule.c" "$comp/../ical/ical_zone.c" -o "$out"
"$out"
