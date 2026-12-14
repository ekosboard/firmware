#!/bin/sh
# Host test of the caldav component (no ESP-IDF): the request, the reading of a multistatus answer in place, and that
# answer through the ical component. Fixtures with the shape of the answers of iCloud, Nextcloud and a server that indents,
# the .ics of the ical component cut into CalDAV objects, cut and mutated answers; all under ASan and UBSan.
# From anywhere: sh run.sh. The calendars are SYNTHETIC. Exit status 0 = every check passed.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
ical=$comp/../ical
out=${TMPDIR:-/tmp}/test_caldav.$$
trap 'rm -f "$out"' EXIT
${CC:-gcc} -std=gnu11 -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I"$comp/include" -I"$ical/include" -I"$ical" \
    "$here/test_caldav.c" "$comp/caldav_multistatus.c" "$comp/caldav_request.c" \
    "$ical/ical.c" "$ical/ical_rrule.c" "$ical/ical_zone.c" -o "$out"
"$out" "$here/fixtures" "$ical/tests/host/fixtures"
