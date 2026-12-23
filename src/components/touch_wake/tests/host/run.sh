#!/bin/sh
# Host test of touch_wake_core.c and touch_wake_store.c (the setting of the touch wake-up, API 0.11.0). From anywhere:
#   sh run.sh            the tests, gcc + ASan + UBSan
#   sh run.sh mutate     the core test against mutated copies of the rule: every mutation must make it fail
# Needs only gcc (or cc) and sed; the timezones are POSIX strings, no tzdata. Exit status 0 = every check passed (mutate: every
# mutation was caught).
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
tmp=$(mktemp -d "${TMPDIR:-/tmp}/touch_wake_host.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
cc_opts="-std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined"

build_core() {     # build_core <core.c> <out>
    ${CC:-gcc} $cc_opts -I"$comp/include" "$here/test_touch_wake_core.c" "$1" -o "$2"
}

if [ "$1" != "mutate" ]; then
    build_core "$comp/touch_wake_core.c" "$tmp/core"
    "$tmp/core"
    ${CC:-gcc} $cc_opts -I"$here/shim" -I"$comp/include" "$here/test_touch_wake_store.c" "$comp/touch_wake_store.c" "$comp/touch_wake_core.c" -o "$tmp/store"
    "$tmp/store"
    exit 0
fi

build_core "$comp/touch_wake_core.c" "$tmp/ref"
"$tmp/ref" > /dev/null
n=0; missed=0
mutate() {    # mutate <sed expression>: the copy must differ from the original and the test must fail on it
    n=$((n + 1))
    sed -e "$1" "$comp/touch_wake_core.c" > "$tmp/m.c"
    if cmp -s "$tmp/m.c" "$comp/touch_wake_core.c"; then
        echo "mutation $n changes nothing: $1"; missed=$((missed + 1)); return
    fi
    if build_core "$tmp/m.c" "$tmp/m" 2> "$tmp/m.err" && "$tmp/m" > /dev/null 2>&1; then
        echo "mutation $n NOT caught: $1"; missed=$((missed + 1))
    fi
}
# text
mutate 's/h > 23 || m > 59)$/h > 24 || m > 59)/'
mutate 's/if (total == 0) /if (0) /'
mutate 's/if (h == 24 \&\& m == 0)/if (h == 24)/'
mutate 's/strlen(s) != 5/strlen(s) < 5/'
mutate "s/s\[2\] != ':'/0/"
mutate "s/s\[0\] < '0' || s\[0\] > '9' || s\[1\] < '0' || s\[1\] > '9'/0/"
mutate 's/if (minutes > TOUCH_WAKE_DAY_MINUTES)/if (0)/'
mutate 's/strcmp(s, DAY_NAMES\[i\]) == 0/strncmp(s, DAY_NAMES[i], 2) == 0/'
# rules
mutate 's/r->start < TOUCH_WAKE_DAY_MINUTES$/r->start <= TOUCH_WAKE_DAY_MINUTES/'
mutate 's/&& r->start != r->end/\&\& 1/'
mutate 's/r->end >= 1 \&\& r->end/r->end >= 0 \&\& r->end/'
mutate 's/(r->days \& ~TOUCH_WAKE_DAYS_ALL) == 0/1/'
mutate 's/if (cfg->enabled \&\& cfg->count == 0)/if (0)/'
mutate 's/cfg->count > TOUCH_WAKE_MAX_RANGES)$/cfg->count > TOUCH_WAKE_MAX_RANGES + 1)/'
mutate 's/blob\[1\] <= 1 \&\& //'
mutate 's/blob\[2\] <= TOUCH_WAKE_MAX_RANGES$/blob[2] <= TOUCH_WAKE_MAX_RANGES + 1/'
mutate 's/len == 3 + 5u \* blob\[2\]/len >= 3 + 5u * blob[2]/'
mutate 's/blob\[0\] == TOUCH_WAKE_BLOB_VERSION/1/'
mutate 's/ok = touch_wake_cfg_valid(&tmp);/ok = true;/'
mutate 's/    if (!ok)$/    if (0)/'
mutate 's/out\[1\] = cfg->enabled ? 1 : 0;/out[1] = 1;/'
mutate 's/p\[1\] = (uint8_t)(cfg->ranges\[i\].start >> 8);/p[1] = 0;/'
mutate 's/p\[3\] = (uint8_t)(cfg->ranges\[i\].end >> 8);/p[3] = 0;/'
# open
mutate 's/return r->days != 0 ? r->days : TOUCH_WAKE_DAYS_ALL;/return r->days;/'
mutate 's/(tm.tm_wday + 6) % 7;            \/\*/(tm.tm_wday + 1) % 7;            \/*/'
mutate 's/const int prev = (wd + 6) % 7;/const int prev = (wd + 1) % 7;/'
mutate 's/minute >= r->start \&\& minute < r->end)/minute > r->start \&\& minute < r->end)/'
mutate 's/minute >= r->start \&\& minute < r->end)/minute >= r->start \&\& minute <= r->end)/'
mutate 's/if (((days >> wd) \& 1) \&\& minute >= r->start)  /if (((days >> wd) \& 1) \&\& minute > r->start)  /'
mutate 's/if (((days >> prev) \& 1) \&\& minute < r->end)/if (((days >> prev) \& 1) \&\& minute <= r->end)/'
mutate 's/if (((days >> prev) \& 1) \&\& minute < r->end)/if (((days >> wd) \& 1) \&\& minute < r->end)/'
# not mutated, because the mutation changes nothing (equivalent): `r->start <= r->end` in touch_wake_ranges_open() and `r->end >= r->start` in
# touch_wake_next_change(), `c < now` and `c > best`: an empty range is skipped by
# touch_wake_range_valid(), a candidate equal to `now` has the state of now, two equal candidates give the same instant; nor the
# validity test in touch_wake_next_change(), since the state of every candidate comes from touch_wake_ranges_open(), which has it.
mutate 's/for (int d = -1; d <= 7; d++)/for (int d = 0; d <= 7; d++)/'
mutate 's/for (int d = -1; d <= 7; d++)/for (int d = -1; d <= 6; d++)/'
mutate 's/local_instant(&base, d + 1, r->end)/local_instant(\&base, d, r->end)/'
mutate 's/if (touch_wake_ranges_open(cfg, c) != state_now)/if (1)/'
mutate 's/!touch_wake_range_valid(r) || !((days_of(r) >> wd) \& 1)/!touch_wake_range_valid(r)/'
mutate 's/if (!touch_wake_range_valid(r)) /if (0) /'
mutate 's/tm.tm_isdst = -1;/tm.tm_isdst = 0;/'
mutate 's/tm.tm_sec = 0;/tm.tm_sec = 30;/'
mutate 's/tm.tm_mday += day_offset;/tm.tm_mday += 0;/'
mutate 's/const int wd = ((base_wd + d) % 7 + 7) % 7;/const int wd = base_wd;/'
# decision
mutate 's/if (cfg == NULL || env == NULL || !cfg->enabled || !env->available)/if (cfg == NULL || env == NULL || !env->available)/'
mutate 's/if (cfg == NULL || env == NULL || !cfg->enabled || !env->available)/if (cfg == NULL || env == NULL || !cfg->enabled)/'
mutate 's/else if (!env->touch_ok)/else if (0)/'
mutate 's/else if (!env->battery_ok)/else if (0)/'
mutate 's/    if (!env->time_valid)$/    if (0)/'
mutate 's/else if (!touch_wake_ranges_open(cfg, now))/else if (0)/'
mutate 's/case TOUCH_WAKE_REASON_BATTERY:         return "battery";/case TOUCH_WAKE_REASON_BATTERY:         return "no_time";/'
echo "$n mutations, $missed not caught"
[ "$missed" -eq 0 ]
