#!/bin/sh
# Host test of battery_logic.c (pure C, no ESP-IDF). From anywhere: sh run.sh
# Needs only gcc (or cc). Exit status 0 = every check passed.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
out=${TMPDIR:-/tmp}/test_battery_logic.$$
trap 'rm -f "$out"' EXIT
${CC:-gcc} -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined \
    -I"$comp/include" "$here/test_battery_logic.c" "$comp/providers/battery_logic.c" -o "$out"
"$out"
