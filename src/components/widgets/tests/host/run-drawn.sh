#!/bin/sh
# Host test of widget_drawn.c (ekos-firmware#67: the data update of a widget that was never drawn), with the real
# simple_date.c over a minimal LVGL (shim_drawn/, stub_drawn_lvgl.c). Needs gcc, nothing else.
# From anywhere: sh run-drawn.sh. Exit status 0 = the defect reproduces without the gate and every check passes.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
out=${TMPDIR:-/tmp}/test_widget_drawn.$$
trap 'rm -f "$out"' EXIT
${CC:-gcc} -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-unused-variable -O1 -g -fsanitize=address,undefined -fno-sanitize=null \
    -fno-sanitize-recover=undefined \
    -I"$here/shim_drawn" -I"$here/lvgl_stub" -I"$comp/include" \
    "$here/test_widget_drawn.c" "$here/stub_drawn_lvgl.c" "$comp/widget_utils/widget_drawn.c" "$comp/widget/simple_date.c" \
    -o "$out"
"$out" reproduce
"$out"
