#!/bin/sh
# Host test of the pure parts of the json_value widget: json_path.c (the path reader) and json_value_logic.c (settings, address
# plan, formatting, states, layout). From anywhere: sh run-json.sh. gcc only (no cJSON, no LVGL, no ESP-IDF), ASan + UBSan.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
https=$comp/../HTTPS_request
tmp=$(mktemp -d "${TMPDIR:-/tmp}/json_value.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
cflags="-std=gnu11 -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -I$comp/include -I$https/include"
${CC:-gcc} $cflags "$here/test_json_path.c" "$comp/widget_utils/json_path.c" -o "$tmp/test_json_path"
"$tmp/test_json_path"
if [ -f "$here/test_json_value_logic.c" ]; then
    ${CC:-gcc} $cflags "$here/test_json_value_logic.c" "$comp/widget_utils/json_value_logic.c" "$comp/widget_utils/json_path.c" \
        "$https/https_url.c" -lm -o "$tmp/test_json_value_logic"
    "$tmp/test_json_value_logic"
fi

# the path reader on a cJSON tree (json_path_tree.c) and its differential test against the one-pass reader
cj=$comp/../../managed_components/espressif__cjson/cJSON
${CC:-gcc} $cflags -I"$cj" "$here/test_json_tree.c" "$comp/widget_utils/json_path_tree.c" "$comp/widget_utils/json_path.c" "$cj/cJSON.c" -lm -o "$tmp/test_json_tree"
"$tmp/test_json_tree"
