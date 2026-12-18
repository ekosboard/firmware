#!/bin/sh
# Host test of the pure parts of the json_value widget: json_path.c (the path reader on a cJSON tree), json_value_logic.c (settings,
# address plan, formatting, states) and the mutations of a few hundred documents against it (test_json_corpus.c). From anywhere:
# sh run-json.sh. gcc only (no LVGL, no ESP-IDF), ASan + UBSan; the cJSON is the one of the managed components.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
https=$comp/../HTTPS_request
cj=$comp/../../managed_components/espressif__cjson/cJSON
tmp=$(mktemp -d "${TMPDIR:-/tmp}/json_value.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
cflags="-std=gnu11 -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -I$comp/include -I$https/include -I$cj"
${CC:-gcc} $cflags "$here/test_json_path.c" "$comp/widget_utils/json_path.c" "$cj/cJSON.c" -lm -o "$tmp/test_json_path"
"$tmp/test_json_path"
${CC:-gcc} $cflags "$here/test_json_tree.c" "$comp/widget_utils/json_path.c" "$cj/cJSON.c" -lm -o "$tmp/test_json_tree"
"$tmp/test_json_tree"
${CC:-gcc} $cflags "$here/test_json_corpus.c" "$comp/widget_utils/json_path.c" "$cj/cJSON.c" -lm -o "$tmp/test_json_corpus"
"$tmp/test_json_corpus" "$here/fixtures"
if [ -f "$here/test_json_value_logic.c" ]; then
    ${CC:-gcc} $cflags "$here/test_json_value_logic.c" "$comp/widget_utils/json_value_logic.c" "$comp/widget_utils/json_path.c" \
        "$https/https_url.c" "$cj/cJSON.c" -lm -o "$tmp/test_json_value_logic"
    "$tmp/test_json_value_logic"
fi
