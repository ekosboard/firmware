#!/bin/sh
# Host test of climate_model.c (layout class, air band states and positions of the indoor climate widget).
# From anywhere: sh run-climate.sh. No ESP-IDF, no LVGL.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
out=${TMPDIR:-/tmp}/test_climate_model.$$
trap 'rm -f "$out"' EXIT
${CC:-gcc} -std=gnu11 -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I"$comp/include" -I"$comp/../filesystem_interface/include" "$here/test_climate_model.c" "$comp/widget_utils/climate_model.c" "$comp/widget_utils/air_quality.c" "$comp/../filesystem_interface/time_format.c" -lm -o "$out"
"$out"
