#!/bin/sh
# Host test of the ical component (no ESP-IDF): fixtures, hand-written expectations, a feed of 2.5 MB, cut and mutated
# fixtures, the POSIX zones against the C library of the host, all under ASan and UBSan; then the largest stack frame
# of the component (the callers run on tasks with a few KB of stack). From anywhere: sh run.sh
# With python-dateutil: the random comparison with dateutil (diff_dateutil.py), `sh run.sh diff [cases] [seed]`.
# The feeds are SYNTHETIC. Exit status 0 = every check passed.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
tmp=$(mktemp -d "${TMPDIR:-/tmp}/ical_host.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
src="$comp/ical.c $comp/ical_rrule.c $comp/ical_zone.c"
cflags="-std=gnu11 -Wall -Wextra -g -I$comp/include -I$comp"

if [ "$1" = diff ]; then
    ${CC:-gcc} $cflags -O2 "$here/ical_cli.c" $src -o "$tmp/ical_cli"
    exec python3 -I "$here/diff_dateutil.py" "$tmp/ical_cli" "${2:-3000}" "${3:-1}"
fi

${CC:-gcc} $cflags -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    "$here/test_ical.c" $src -o "$tmp/test_ical"
"$tmp/test_ical" "$here/fixtures"

# stack: the largest frame of the component, compiled as for the board (-Os)
${CC:-gcc} $cflags -Os -fstack-usage -c $src -o /dev/null 2>/dev/null || true
(cd "$tmp" && for f in ical ical_rrule ical_zone; do ${CC:-gcc} $cflags -Os -fstack-usage -c "$comp/$f.c" -o "$f.o"; done
 cat ./*.su | sort -t"$(printf '\t')" -k2 -n -r | head -5 | awk -F'\t' '{printf "stack frame %5d bytes  %s\n", $2, $1}'
 max=$(cat ./*.su | awk -F'\t' '{ if ($2 > m) m = $2 } END { print m + 0 }')
 if [ "$max" -gt 512 ]; then echo "FAIL: a frame of $max bytes (limit 512 on the host, where va_list is bigger than on the board)"; exit 1; fi)
echo "ical host test: ok"
