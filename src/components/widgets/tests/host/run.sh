#!/bin/sh
# Host test of weather_data.c (cJSON only, no ESP-IDF): settings, URLs, the reply of One Call 3.0 (parse, rounding,
# bad bodies, truncation at every length, random mutations) under ASan and UBSan. From anywhere: sh run.sh [fuzz]
# Needs gcc and the cJSON of the managed components (present after one build) or CJSON_DIR=<dir with cJSON.c>.
# The fixtures are SYNTHETIC replies with the shape of One Call (exclude=minutely,hourly,alerts): no real data.
# Exit status 0 = every check passed.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
cjson=${CJSON_DIR:-$comp/../../managed_components/espressif__cjson/cJSON}
if [ ! -f "$cjson/cJSON.c" ]; then
    echo "cJSON.c not found in $cjson (build once, or set CJSON_DIR)" >&2
    exit 2
fi
out=${TMPDIR:-/tmp}/test_weather_data.$$
trap 'rm -f "$out"' EXIT
${CC:-gcc} -std=gnu11 -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I"$comp/include" -I"$comp/../filesystem_interface/include" -I"$cjson" "$here/test_weather_data.c" "$comp/widget_utils/weather_data.c" "$comp/../filesystem_interface/time_format.c" "$cjson/cJSON.c" -lm -o "$out"
"$out" "$here/fixtures/onecall_metric.json" "$here/fixtures/onecall_imperial.json" "$@"
