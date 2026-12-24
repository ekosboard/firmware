#!/bin/sh
# Host tests of the side bar: side_bar_model.c (the geometry and the choices of the bar, design SPEC 4) and
# side_bar_status.c (the two flags of the alert box).
# From anywhere: sh run-side-bar.sh. Needs gcc. Exit status 0 = every check passed.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
out=${TMPDIR:-/tmp}/test_side_bar.$$
trap 'rm -f "$out.model" "$out.status"' EXIT
cflags="-std=gnu11 -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined"
${CC:-gcc} $cflags -I"$comp/include" -I"$comp/../UI/include" -I"$comp/../filesystem_interface/include" "$here/test_side_bar_model.c" \
    "$comp/widget_utils/side_bar_model.c" "$comp/../filesystem_interface/time_format.c" -o "$out.model" -lm
${CC:-gcc} $cflags -I"$comp/include" "$here/test_side_bar_status.c" "$comp/widget_utils/side_bar_status.c" \
    -o "$out.status"
"$out.model"
"$out.status"
