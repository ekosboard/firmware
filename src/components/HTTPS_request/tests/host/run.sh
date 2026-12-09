#!/bin/sh
# Host test of crt_candidate.c (no ESP-IDF, no mbedtls: a model of the structures in stub/), ASan + UBSan + LeakSanitizer.
# From anywhere: sh run.sh. Exit status 0 = every check passed.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
tmp=$(mktemp -d "${TMPDIR:-/tmp}/crt_host.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
${CC:-gcc} -std=gnu11 -Wall -Wextra -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I"$here/stub" -I"$comp/include" "$here/test_crt_candidate.c" "$comp/crt_candidate.c" -o "$tmp/test_crt_candidate"
ASAN_OPTIONS=detect_leaks=1 "$tmp/test_crt_candidate"
if ASAN_OPTIONS=detect_leaks=1 "$tmp/test_crt_candidate" control >/dev/null 2>&1; then
    echo "FAIL: the control (candidates freed without the fix) was not reported as a leak"
    exit 1
fi
echo "control without the fix: leaks found, as expected"
