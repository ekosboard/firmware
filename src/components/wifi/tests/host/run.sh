#!/bin/sh
# Host tests of the Wi-Fi rejoin during a configuration window (ekos-firmware#72). From anywhere: sh run.sh [-v]
#  - test_wifi_rejoin: wifi_rejoin_policy.c (pure C) against a model of the event handler and the driver
#  - test_wifi_rejoin_glue: wifi_rejoin.c (timer, order of the calls of a round) with ESP-IDF replaced by shim/
# Needs only gcc (or cc). Exit status 0 = every check passed.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
tmp=$(mktemp -d "${TMPDIR:-/tmp}/wifi_rejoin_host.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
cc_opts="-std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined"

${CC:-gcc} $cc_opts -I"$comp/include" "$here/test_wifi_rejoin.c" "$comp/wifi_rejoin_policy.c" -o "$tmp/policy"
"$tmp/policy" "$@"

${CC:-gcc} $cc_opts -I"$here/shim" -I"$comp/include" "$here/test_wifi_rejoin_glue.c" "$comp/wifi_rejoin.c" \
    "$comp/wifi_rejoin_policy.c" -o "$tmp/glue"
"$tmp/glue"
