#!/bin/sh
# Host tests of timezone_posix.c, config_session.c and time_format.c (pure C, no ESP-IDF; the first compares with the host libc's tzset).
# From anywhere: sh run.sh
# Needs only gcc (or cc). Exit status 0 = every check passed.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
out=${TMPDIR:-/tmp}/test_fs_interface.$$
trap 'rm -f "$out.tz" "$out.cs" "$out.tf"' EXIT
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined \
    -I"$comp/include" "$here/test_timezone_posix.c" "$comp/timezone_posix.c" -o "$out.tz"
"$out.tz"
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined \
    -I"$comp/include" "$here/test_config_session.c" "$comp/config_session.c" -o "$out.cs"
"$out.cs"
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined \
    -I"$comp/include" "$here/test_time_format.c" "$comp/time_format.c" -o "$out.tf"
"$out.tf"
