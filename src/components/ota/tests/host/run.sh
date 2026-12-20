#!/bin/sh
# Host test of ota_session.c (pure C, no ESP-IDF) and of the auth rule of the OTA routes (http_auth_policy.c).
# From anywhere: sh run.sh. Needs only gcc (or cc). Exit status 0 = every check passed.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
http=$comp/../HTTP_server
out=${TMPDIR:-/tmp}/test_ota_session.$$
trap 'rm -f "$out"' EXIT
${CC:-gcc} -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined \
    -I"$comp/include" -I"$http/include" "$here/test_ota_session.c" "$comp/ota_session.c" \
    "$http/utils/http_auth_policy.c" "$http/utils/http_route.c" -o "$out"
"$out"
