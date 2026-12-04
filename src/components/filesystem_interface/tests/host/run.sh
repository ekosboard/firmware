#!/bin/sh
# Host test of timezone_posix.c (pure C, no ESP-IDF; compares with the host libc's tzset). From anywhere: sh run.sh
# Needs only gcc (or cc). Exit status 0 = every check passed.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
out=${TMPDIR:-/tmp}/test_timezone_posix.$$
trap 'rm -f "$out"' EXIT
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined \
    -I"$comp/include" "$here/test_timezone_posix.c" "$comp/timezone_posix.c" -o "$out"
"$out"
