#!/bin/sh
# Host tests of the HTTP server: the bodies of POST /api/system/config/session, /time-format, /time and /touch-wake (cfg_*_body.c with
# config_session.c, time_format.c, clock_source_core.c and touch_wake_core.c), the depth bound of the JSON bodies (json_limits.c), and the Wi-Fi
# handlers compiled as they are against shim/ (test_handlers.c). No ESP-IDF, only cJSON. From anywhere: sh run.sh. Needs gcc (or cc) and cJSON.c: the managed component of the build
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
trap 'rm -f "$out" "$out.tf" "$out.tm" "$out.tw" "$out.jl" "$out.jd" "$out.hb" "$out.bc" "$out.h" "$out.hr" "$out.hv"; rm -rf "$out.cj"' EXIT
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
tw=$http/../touch_wake
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -I"$http/api/system/config" -I"$http/include" -I"$tw/include" -I"$cj" \
    "$here/test_cfg_touch_wake_body.c" "$http/api/system/config/cfg_touch_wake_body.c" "$http/utils/json_limits.c" "$tw/touch_wake_core.c" "$cj/cJSON.c" -lm -o "$out.tw"
"$out.tw"
"$out.tm"

# json_limits.c: the scan and json_parse_limited() with the default cJSON, then the scan against a cJSON whose nesting limit is 6
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -I"$http/include" -I"$cj" \
    "$here/test_json_limits.c" "$http/utils/json_limits.c" "$cj/cJSON.c" -lm -o "$out.jl"
"$out.jl"
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -DTEST_DIFFERENTIAL -DTEST_LIMIT=6 -DCJSON_NESTING_LIMIT=6 \
    -I"$http/include" -I"$cj" "$here/test_json_limits.c" "$http/utils/json_limits.c" "$cj/cJSON.c" -lm -o "$out.jd"
"$out.jd"

# the caps and the depth against the biggest real bodies (from the limits of the widgets)
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -I"$http/include" -I"$http/../widgets/include" \
    -I"$http/../HTTPS_request/include" -I"$cj" "$here/test_body_caps.c" "$http/utils/json_limits.c" "$cj/cJSON.c" -lm -o "$out.bc"
"$out.bc"

# http_body.c: the reading of a body that stalls (a script of events, a model)
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -I"$http/include" \
    "$here/test_http_body.c" "$http/utils/http_body.c" -o "$out.hb"
"$out.hb"

# http_route.c and the access table (the route is the path, the query string is not part of it), http_validate.c (screen number, lengths)
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -I"$http/include" \
    "$here/test_http_route.c" "$http/utils/http_route.c" "$http/utils/http_auth_policy.c" -o "$out.hr"
"$out.hr"
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -I"$http/include" \
    "$here/test_http_validate.c" "$http/utils/http_validate.c" -lm -o "$out.hv"
"$out.hv"

# the Wi-Fi handlers as they are, with the HTTP server and the NVS replaced by shim/ and the test (the files are the firmware's:
# an unused static of wifi_switch.c and a sign comparison of the old code are not what this build is for)
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -Wno-unused-variable -Wno-sign-compare -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I"$here/shim" -I"$http/include" -I"$http/../wifi/include" -I"$cj" "$here/test_handlers.c" \
    "$http/api/system/wifi/wifi_credentials.c" "$http/api/system/wifi/wifi_switch.c" \
    "$http/utils/read_http_request_content.c" "$http/utils/http_body.c" "$http/utils/json_limits.c" "$http/utils/http_validate.c" "$cj/cJSON.c" -lm -o "$out.h"
"$out.h"

# the screen handlers (a screen number is a whole number below MAX_SCREEN, from a body and from a query string), as they are
out2=${out}.sc
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -Wno-unused-variable -Wno-sign-compare -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I"$here/shim" -I"$http/include" -I"$cj" "$here/test_screens.c" \
    "$http/api/ui/screens/scr_active.c" "$http/api/ui/screens/scr_refresh.c" "$http/api/ui/screens/scr_schedule.c" \
    "$http/utils/http_query.c" "$http/utils/http_validate.c" "$http/utils/json_limits.c" "$cj/cJSON.c" -lm -o "$out2"
"$out2"
rm -f "$out2"
