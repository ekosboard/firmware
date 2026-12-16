#!/bin/sh
# Host test of epd_plane_write.c (the block write of an e-paper plane, pure C, no ESP-IDF).
# From anywhere: sh run.sh. Needs only gcc (or cc). Exit status 0 = every check passed.
# Then it compiles two broken copies of the function: the test must fail on both.
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
tmp=${TMPDIR:-/tmp}/test_plane_write.$$
mkdir -p "$tmp"
trap 'rm -rf "$tmp"' EXIT
build() { # build <source> <out>
    ${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
        -I"$comp/include" "$here/test_plane_write.c" "$1" -o "$2"
}
build "$comp/epd_plane_write.c" "$tmp/good"
"$tmp/good"

# mutations: the test has to notice them
sed 's/src + pos, n/src, n/' "$comp/epd_plane_write.c" > "$tmp/m1.c"
sed 's/pos += n;/pos += n - 1;/' "$comp/epd_plane_write.c" > "$tmp/m2.c"
sed 's/st.block_failed = 1;/st.block_failed = 1; pos++;/' "$comp/epd_plane_write.c" > "$tmp/m3.c"
for m in m1 m2 m3; do
    cmp -s "$comp/epd_plane_write.c" "$tmp/$m.c" && { echo "mutation $m changed nothing"; exit 1; }
    build "$tmp/$m.c" "$tmp/$m" 2>/dev/null
    if "$tmp/$m" >/dev/null 2>&1; then echo "mutation $m NOT detected"; exit 1; fi
    echo "mutation $m detected"
done
