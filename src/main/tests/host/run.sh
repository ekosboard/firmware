#!/bin/sh
# Host test of sleep_wake.c (pure C, no ESP-IDF). From anywhere: sh run.sh
# Needs only gcc (or cc). Exit status 0 = every check passed.
set -e
here=$(cd "$(dirname "$0")" && pwd)
main=$here/../..
out=${TMPDIR:-/tmp}/test_sleep_wake.$$
trap 'rm -f "$out"' EXIT
${CC:-gcc} -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined \
    -I"$main/include" "$here/test_sleep_wake.c" "$main/sleep_wake.c" -o "$out"
"$out"
