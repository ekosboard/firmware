#!/bin/sh
# Host test of clock_source_core.c (fw#68). From anywhere: sh run.sh            the test, gcc + ASan + UBSan
#                                                          sh run.sh mutate     the same test against mutated copies of the rule:
#                                                                               every mutation must make it fail
# Needs only gcc (or cc) and sed. Exit status 0 = every check passed (mutate: every mutation was caught).
set -e
here=$(cd "$(dirname "$0")" && pwd)
comp=$here/../..
tmp=$(mktemp -d "${TMPDIR:-/tmp}/clock_source_host.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
cc_opts="-std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined"

build() {     # build <core.c> <out>
    ${CC:-gcc} $cc_opts -I"$comp/include" "$here/test_clock_source_core.c" "$1" -lm -o "$2"
}

if [ "$1" != "mutate" ]; then
    build "$comp/clock_source_core.c" "$tmp/test"
    "$tmp/test"
    exit 0
fi

build "$comp/clock_source_core.c" "$tmp/ref"
"$tmp/ref" > /dev/null
n=0; missed=0
mutate() {    # mutate <sed expression>: the copy must differ from the original and the test must fail on it
    n=$((n + 1))
    sed -e "$1" "$comp/clock_source_core.c" > "$tmp/m.c"
    if cmp -s "$tmp/m.c" "$comp/clock_source_core.c"; then
        echo "mutation $n changes nothing: $1"; missed=$((missed + 1)); return
    fi
    if build "$tmp/m.c" "$tmp/m" 2> "$tmp/m.err" && "$tmp/m" > /dev/null 2>&1; then
        echo "mutation $n NOT caught: $1"; missed=$((missed + 1))
    fi
}
mutate 's/epoch >= (double)CLOCK_EPOCH_MIN/epoch > (double)CLOCK_EPOCH_MIN/'
mutate 's/epoch < (double)CLOCK_EPOCH_MAX/epoch <= (double)CLOCK_EPOCH_MAX/'
mutate 's/epoch >= (double)CLOCK_EPOCH_MIN \&\& /epoch >= (double)CLOCK_EPOCH_MIN || /'
mutate 's/now->has_age \&\& now->age_s < CLOCK_SNTP_GUARD_S/now->has_age \&\& now->age_s <= CLOCK_SNTP_GUARD_S/'
mutate 's/now->has_age \&\& now->age_s < CLOCK_SNTP_GUARD_S/now->age_s < CLOCK_SNTP_GUARD_S/'
mutate 's/now->source == CLOCK_SOURCE_SNTP \&\& /now->source != CLOCK_SOURCE_NONE \&\& /'
mutate 's/now->age_s < CLOCK_SNTP_GUARD_S/now->age_s < CLOCK_SNTP_GUARD_S * 2/'
mutate 's/if (!clock_epoch_in_range(epoch))/if (0)/'
mutate 's/    if (!clock_valid)/    if (0)/'
mutate 's/v.source = CLOCK_SOURCE_SNTP;$/v.source = CLOCK_SOURCE_NONE;/'
mutate 's/v.source = (clock_source_t)st->source;/v.source = CLOCK_SOURCE_SNTP;/'
mutate 's/v.has_age = true;/v.has_age = false;/'
mutate 's/(now_epoch > st->set_epoch) ? now_epoch - st->set_epoch : 0/now_epoch - st->set_epoch/'
mutate 's/(now_epoch > st->set_epoch) ? now_epoch - st->set_epoch : 0/(now_epoch > st->set_epoch) ? now_epoch - st->set_epoch + 1 : 0/'
mutate 's/return st->check == state_check(st);/return true;/'
mutate 's/st->magic != CLOCK_STATE_MAGIC/st->magic == 0/'
mutate 's/st->source != (uint32_t)CLOCK_SOURCE_SNTP \&\& st->source != (uint32_t)CLOCK_SOURCE_APP/0/'
mutate 's/st->set_epoch < CLOCK_VALID_MIN_S || st->set_epoch >= CLOCK_EPOCH_MAX/0/'
mutate 's/st->set_epoch < CLOCK_VALID_MIN_S/st->set_epoch < 0/'
mutate 's/st->set_epoch >= CLOCK_EPOCH_MAX/st->set_epoch > CLOCK_EPOCH_MAX/'
mutate '/h = fnv_step(h, (uint32_t)((uint64_t)st->set_epoch >> 32));/d'
mutate '/h = fnv_step(h, (uint32_t)((uint64_t)st->set_epoch \& 0xffffffffu));/d'
mutate '/h = fnv_step(h, st->source);/d'
mutate '/h = fnv_step(h, st->magic);/d'
mutate 's/st->source = (uint32_t)source;/st->source = (uint32_t)CLOCK_SOURCE_SNTP;/'
mutate 's/st->set_epoch = set_epoch;/st->set_epoch = set_epoch + 1;/'
mutate 's/case CLOCK_SOURCE_APP:  return "app";/case CLOCK_SOURCE_APP:  return "sntp";/'
echo "$n mutations, $missed not caught"
[ "$missed" -eq 0 ]
