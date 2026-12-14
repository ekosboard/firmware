#!/bin/sh
# Host test of screen_requests.c (the queue of the screen manager task, pure C, no ESP-IDF).
# From anywhere: sh run.sh. Needs only gcc (or cc). Exit status 0 = every check passed.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
out=${TMPDIR:-/tmp}/test_screen_requests.$$
trap 'rm -f "$out"' EXIT
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -pthread \
    -I"$comp/include" "$here/test_screen_requests.c" "$comp/screen_requests.c" -o "$out"
"$out"
