#!/bin/sh
# Host test of widget_align.c (fw#79). From anywhere: sh run-align.sh. Needs gcc. Exit status 0 = every check passed.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
out=${TMPDIR:-/tmp}/test_widget_align.$$
trap 'rm -f "$out"' EXIT
${CC:-gcc} -std=gnu11 -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I"$comp/include" "$here/test_widget_align.c" "$comp/widget_utils/widget_align.c" -o "$out"
"$out"
