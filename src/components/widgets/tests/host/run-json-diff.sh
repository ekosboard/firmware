#!/bin/sh
# Differential test of the two readers of json_value (old one-pass reader against the cJSON tree): prints every difference by kind.
# From anywhere: sh run-json-diff.sh. gcc, ASan + UBSan, the cJSON of the managed components.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
cj=$comp/../../managed_components/espressif__cjson/cJSON
tmp=$(mktemp -d "${TMPDIR:-/tmp}/json_diff.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
${CC:-gcc} -std=gnu11 -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -I"$comp/include" -I"$cj" \
    "$here/test_json_diff.c" "$comp/widget_utils/json_path.c" "$comp/widget_utils/json_path_tree.c" "$cj/cJSON.c" -lm -o "$tmp/test_json_diff"
"$tmp/test_json_diff" "$here/fixtures"
