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
build() { # build <test> <source> <out>
    ${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined $EXTRA \
        -I"$comp/include" "$here/$1" "$2" -o "$3"
}
build test_plane_write.c "$comp/epd_plane_write.c" "$tmp/good"
"$tmp/good"
build test_area_write.c "$comp/epd_plane_write.c" "$tmp/good_area"
${CC:-gcc} -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -pthread \
    -I"$comp/include" "$here/test_refresh_counter.c" "$comp/epd_refresh_counter.c" -o "$tmp/good_counter"
"$tmp/good_counter"
"$tmp/good_area"

# mutations: the test has to notice them
sed 's/src + pos, n/src, n/' "$comp/epd_plane_write.c" > "$tmp/m1.c"
sed 's/pos += n;/pos += n - 1;/' "$comp/epd_plane_write.c" > "$tmp/m2.c"
sed '0,/st.block_failed = 1;/s//st.block_failed = 1; pos++;/' "$comp/epd_plane_write.c" > "$tmp/m3.c"
for m in m1 m2 m3; do
    cmp -s "$comp/epd_plane_write.c" "$tmp/$m.c" && { echo "mutation $m changed nothing"; exit 1; }
    EXTRA=-Wno-error build test_plane_write.c "$tmp/$m.c" "$tmp/$m" 2>/dev/null
    if "$tmp/$m" >/dev/null 2>&1; then echo "mutation $m NOT detected"; exit 1; fi
    echo "mutation $m detected"
done

# mutations of the area and fill functions (the second test must notice them)
sed 's/src + r \* stride/src + r * row_bytes/' "$comp/epd_plane_write.c" > "$tmp/a1.c"
sed '0,/^ *fill = 0;/{/^ *fill = 0;/d}' "$comp/epd_plane_write.c" > "$tmp/a2.c"
sed '0,/for (size_t i = 0; i < fill; i++) {/s//for (size_t i = 1; i < fill; i++) {/' "$comp/epd_plane_write.c" > "$tmp/a3.c"
sed 's/memset(bounce, value, len < bounce_size ? len : bounce_size);//' "$comp/epd_plane_write.c" > "$tmp/a4.c"
sed 's/ops->data_byte(ops->ctx, value);/ops->data_byte(ops->ctx, (uint8_t)(value + 1));/' "$comp/epd_plane_write.c" > "$tmp/a5.c"
for m in a1 a2 a3 a4 a5; do
    cmp -s "$comp/epd_plane_write.c" "$tmp/$m.c" && { echo "mutation $m changed nothing"; exit 1; }
    EXTRA=-Wno-error build test_area_write.c "$tmp/$m.c" "$tmp/$m" 2>/dev/null
    if "$tmp/$m" >/dev/null 2>&1; then echo "mutation $m NOT detected"; exit 1; fi
    echo "mutation $m detected"
done

# mutations of the counter: the test must notice them
sed 's/next = (old < COUNT_MAX) ? old + 1 : old;/next = old;/' "$comp/epd_refresh_counter.c" > "$tmp/c1.c"
sed 's/return (atomic_load(&c->state) \& ~MARK) >= every;/return (atomic_load(\&c->state) \& ~MARK) > every;/' "$comp/epd_refresh_counter.c" > "$tmp/c2.c"
sed 's/atomic_store(&c->state, MARK);/atomic_store(\&c->state, 0);/' "$comp/epd_refresh_counter.c" > "$tmp/c3.c"
sed 's/} while (!atomic_compare_exchange_weak(&c->state, &old, next));/} while (0); atomic_store(\&c->state, next);/' "$comp/epd_refresh_counter.c" > "$tmp/c4.c"
for m in c1 c2 c3 c4; do
    cmp -s "$comp/epd_refresh_counter.c" "$tmp/$m.c" && { echo "mutation $m changed nothing"; exit 1; }
    ${CC:-gcc} -std=gnu11 -O1 -g -pthread -I"$comp/include" "$here/test_refresh_counter.c" "$tmp/$m.c" -o "$tmp/$m" 2>/dev/null
    if "$tmp/$m" >/dev/null 2>&1; then echo "mutation $m NOT detected"; exit 1; fi
    echo "mutation $m detected"
done
