#!/bin/sh
# Host tests of the bodies of POST /api/system/config/session, /time-format and /time (cfg_*_body.c with config_session.c,
# time_format.c and clock_source_core.c; no ESP-IDF, only
# cJSON). From anywhere: sh run.sh. Needs gcc (or cc) and cJSON.c: the managed component of the build
# (src/managed_components/espressif__cjson/cJSON, there once the project was configured), the copy of the IDF component
# manager cache, or CJSON_DIR. Exit status 0 = every check passed.
set -e
here=$(cd "$(dirname "$0")" && pwd)
http=$here/../..
fs=$http/../filesystem_interface
cj=${CJSON_DIR:-$http/../../managed_components/espressif__cjson/cJSON}
if [ ! -f "$cj/cJSON.c" ]; then
    cj=$(ls -d "$HOME"/.cache/Espressif/ComponentManager/*/espressif__cjson_*/cJSON 2>/dev/null | tail -n 1)
fi
if [ ! -f "$cj/cJSON.c" ]; then
    echo "cJSON.c not found: set CJSON_DIR to the folder that holds cJSON.c and cJSON.h" >&2
    exit 2
fi
out=${TMPDIR:-/tmp}/test_cfg_session_body.$$
trap 'rm -f "$out" "$out.tf" "$out.tm"' EXIT
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined \
    -I"$http/api/system/config" -I"$fs/include" -I"$cj" "$here/test_cfg_session_body.c" \
    "$http/api/system/config/cfg_session_body.c" "$fs/config_session.c" "$cj/cJSON.c" -lm -o "$out"
"$out"
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined \
    -I"$http/api/system/config" -I"$fs/include" -I"$cj" "$here/test_cfg_time_format_body.c" \
    "$http/api/system/config/cfg_time_format_body.c" "$fs/time_format.c" "$cj/cJSON.c" -lm -o "$out.tf"
"$out.tf"
clock=$http/../clock_source
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined \
    -I"$http/api/system/config" -I"$clock/include" -I"$cj" "$here/test_cfg_time_body.c" \
    "$http/api/system/config/cfg_time_body.c" "$clock/clock_source_core.c" "$cj/cJSON.c" -lm -o "$out.tm"
"$out.tm"
