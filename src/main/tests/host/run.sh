#!/bin/sh
# Host tests of sleep_wake.c and wifi_cycle.c (pure C, no ESP-IDF). From anywhere: sh run.sh
# Needs only gcc (or cc). Exit status 0 = every check passed.
set -e
here=$(cd "$(dirname "$0")" && pwd)
main=$here/../..
out=${TMPDIR:-/tmp}/test_main.$$
trap 'rm -f "$out.sleep_wake" "$out.wifi_cycle"' EXIT
for t in sleep_wake wifi_cycle; do
    ${CC:-gcc} -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined \
        -I"$main/include" "$here/test_$t.c" "$main/$t.c" -o "$out.$t"
    "$out.$t"
done
