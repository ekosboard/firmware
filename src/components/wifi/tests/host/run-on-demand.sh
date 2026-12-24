#!/bin/sh
# Host test of wifi_on_demand.c: the network a touch window offers to the widgets (http_button). From anywhere:
#   sh run-on-demand.sh          the test, gcc + ASan + UBSan, four threads asking while the window closes
#   sh run-on-demand.sh mutate   the test against mutated copies of the file: every mutation must make it fail
# Needs only gcc (or cc) and sed. Exit status 0 = every check passed (mutate: every mutation was caught).
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
tmp=$(mktemp -d "${TMPDIR:-/tmp}/wifi_on_demand_host.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
cc_opts="-std=gnu11 -Wall -Wextra -Werror -O1 -g -pthread -fsanitize=address,undefined -fno-sanitize-recover=undefined"

build() {     # build <wifi_on_demand.c> <out>
    ${CC:-gcc} $cc_opts -I"$comp/include" "$here/test_wifi_on_demand.c" "$1" -o "$2"
}

if [ "$1" != "mutate" ]; then
    build "$comp/wifi_on_demand.c" "$tmp/t"
    timeout 120 "$tmp/t"
    exit 0
fi

build "$comp/wifi_on_demand.c" "$tmp/ref"
"$tmp/ref" > /dev/null
n=0; missed=0
mutate() {
    n=$((n + 1))
    sed -e "$1" "$comp/wifi_on_demand.c" > "$tmp/m.c"
    if cmp -s "$tmp/m.c" "$comp/wifi_on_demand.c"; then
        echo "mutation $n changes nothing: $1"; missed=$((missed + 1)); return
    fi
    if build "$tmp/m.c" "$tmp/m" 2> "$tmp/m.err" && timeout 60 "$tmp/m" > /dev/null 2>&1; then
        echo "mutation $n NOT caught: $1"; missed=$((missed + 1))
    fi
}
# open / close
mutate 's/    if (start == NULL)$/    if (0)/'
mutate 's/__atomic_fetch_or(&s_state, OPEN_BIT, __ATOMIC_SEQ_CST);/;/'
mutate 's/__atomic_store_n(&s_start, start, __ATOMIC_SEQ_CST);/;/'
mutate '/^void wifi_on_demand_close/,/^}/s/__atomic_fetch_and(&s_state, ~OPEN_BIT, __ATOMIC_SEQ_CST);/;/'
mutate 's/return (__atomic_load_n(&s_state, __ATOMIC_SEQ_CST) \& OPEN_BIT) != 0;/return true;/'
# acquire
mutate 's/if ((cur \& OPEN_BIT) == 0)$/if (0)/'
mutate 's/cur + 1, false/cur + 2, false/'
mutate 's/if (start != NULL \&\& start())/if (start != NULL)/'
mutate 's/    __atomic_fetch_sub(&s_state, 1, __ATOMIC_SEQ_CST);/    ;/'
# release
mutate 's/if ((cur \& USERS_MASK) == 0)$/if (0)/'
mutate 's/cur - 1, false/cur - 2, false/'
mutate 's/return __atomic_load_n(&s_state, __ATOMIC_SEQ_CST) \& USERS_MASK;/return 0;/'

echo "$n mutations, $missed not caught"
[ "$missed" -eq 0 ]
