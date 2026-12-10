#!/bin/sh
# Host test of side_bar_model.c (the geometry and the choices of the side bar, design SPEC 4).
# From anywhere: sh run-side-bar.sh. Needs gcc. Exit status 0 = every check passed.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
out=${TMPDIR:-/tmp}/test_side_bar_model.$$
trap 'rm -f "$out"' EXIT
${CC:-gcc} -std=gnu11 -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I"$comp/include" -I"$comp/../UI/include" "$here/test_side_bar_model.c" "$comp/widget_utils/side_bar_model.c" -o "$out" -lm
"$out"
