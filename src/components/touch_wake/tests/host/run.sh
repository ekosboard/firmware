#!/bin/sh
# Host test of touch_wake_core.c, touch_wake_store.c (the setting of the touch wake-up, API 0.11.0), touch_wake_sleep.c (what a light
# sleep does with it: the plan, the cut timer, the pre-filter, the lock) and touch_window.c (lot 3: the delays and the cap of the touch window). From anywhere:
#   sh run.sh            the tests, gcc + ASan + UBSan
#   sh run.sh mutate     the tests against mutated copies of the rules: every mutation must make them fail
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
    ${CC:-gcc} $cc_opts -I"$comp/include" "$here/test_touch_wake_sleep.c" "$comp/touch_wake_sleep.c" "$comp/touch_wake_core.c" -o "$tmp/sleep"
    "$tmp/sleep"
    ${CC:-gcc} $cc_opts -I"$comp/include" "$here/test_touch_window.c" "$comp/touch_window.c" -o "$tmp/window"
    "$tmp/window"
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

# ---- touch_wake_sleep.c: the same, against its own test
build_sleep() {    # build_sleep <sleep.c> <out>
    ${CC:-gcc} $cc_opts -I"$comp/include" "$here/test_touch_wake_sleep.c" "$1" "$comp/touch_wake_core.c" -o "$2"
}
build_sleep "$comp/touch_wake_sleep.c" "$tmp/sref"
"$tmp/sref" > /dev/null
mutate_sleep() {
    n=$((n + 1))
    sed -e "$1" "$comp/touch_wake_sleep.c" > "$tmp/s.c"
    if cmp -s "$tmp/s.c" "$comp/touch_wake_sleep.c"; then
        echo "sleep mutation $n changes nothing: $1"; missed=$((missed + 1)); return
    fi
    if build_sleep "$tmp/s.c" "$tmp/sm" 2> "$tmp/s.err" && "$tmp/sm" > /dev/null 2>&1; then
        echo "sleep mutation $n NOT caught: $1"; missed=$((missed + 1))
    fi
}
# plan
mutate_sleep 's/e.touch_ok = true;/e.touch_ok = env->touch_ok;/'
mutate_sleep 's/out->locked = d.active;/out->locked = false;/'
mutate_sleep 's/out->locked = d.active;/out->locked = true;/'
mutate_sleep 's/    out->arm = d.active;/    out->arm = true;/'
mutate_sleep 's/if (!d.active \&\& d.reason != TOUCH_WAKE_REASON_OUTSIDE_RANGE)/if (!d.active)/'
mutate_sleep 's/if (!d.active \&\& d.reason != TOUCH_WAKE_REASON_OUTSIDE_RANGE)/if (0)/'
mutate_sleep 's/\* 1000u + TOUCH_WAKE_BOUND_MARGIN_MS;/* 1000u;/'
mutate_sleep 's/cap_ms + TOUCH_WAKE_BOUND_SLACK_MS < timer_ms/cap_ms < timer_ms/'
mutate_sleep 's/cap_ms + TOUCH_WAKE_BOUND_SLACK_MS < timer_ms/cap_ms + TOUCH_WAKE_BOUND_SLACK_MS <= timer_ms/'
mutate_sleep 's/cap_ms + TOUCH_WAKE_BOUND_SLACK_MS < timer_ms/1/'
mutate_sleep 's/out->capped = true;/out->capped = false;/'
mutate_sleep 's/out->timer_ms = (uint32_t)cap_ms;/out->timer_ms = timer_ms;/'
mutate_sleep 's/    if (locked)$/    if (0)/'
mutate_sleep 's/(uint64_t)(when - now) \* 1000u/(uint64_t)(when - now) * 100u/'
# classify
mutate_sleep 's/    if (button_low)$/    if (0)/'
mutate_sleep 's/if (armed \&\& (cause_gpio || (refused \&\& int_low)))/if (cause_gpio || (refused \&\& int_low))/'
mutate_sleep 's/if (armed \&\& (cause_gpio || (refused \&\& int_low)))/if (armed \&\& cause_gpio)/'
mutate_sleep 's/if (armed \&\& (cause_gpio || (refused \&\& int_low)))/if (armed \&\& (cause_gpio || refused))/'
mutate_sleep 's/if (capped \&\& cause_timer \&\& !cause_gpio \&\& !refused)/if (capped \&\& cause_timer \&\& !cause_gpio)/'
mutate_sleep 's/if (capped \&\& cause_timer \&\& !cause_gpio \&\& !refused)/if (cause_timer \&\& !cause_gpio \&\& !refused)/'
mutate_sleep 's/if (capped \&\& cause_timer \&\& !cause_gpio \&\& !refused)/if (capped \&\& !refused)/'
# retry
mutate_sleep 's/plan->arm = false;/plan->arm = true;/'
mutate_sleep 's/if (plan->timer_ms > TOUCH_WAKE_ARM_RETRY_MS)/if (plan->timer_ms >= TOUCH_WAKE_ARM_RETRY_MS)/'
mutate_sleep 's/        plan->timer_ms = TOUCH_WAKE_ARM_RETRY_MS;/        plan->timer_ms = TOUCH_WAKE_ARM_RETRY_MS * 2;/'
mutate_sleep 's/        plan->capped = true;/        plan->capped = false;/'
# rest
mutate_sleep 's/if (elapsed_ms < 0)/if (0)/'
# not mutated, because the mutation changes nothing (equivalent): `elapsed_ms >= total_ms` in touch_wake_rest() against `>` (a rest of 0 is below the
# minimum anyway; the test is there to keep the subtraction from going under zero)
mutate_sleep 's/rest < TOUCH_WAKE_MIN_REST_MS/rest <= TOUCH_WAKE_MIN_REST_MS/'
mutate_sleep 's/rest < TOUCH_WAKE_MIN_REST_MS/0/'
# pre-filter
mutate_sleep 's/ || !t->read_ok)/)/'
mutate_sleep 's/    if (!d->active)$/    if (0)/'
mutate_sleep 's/case TOUCH_WAKE_REASON_OUTSIDE_RANGE:   return TOUCH_WAKE_PRE_OUTSIDE_RANGE;/case TOUCH_WAKE_REASON_OUTSIDE_RANGE:   return TOUCH_WAKE_PRE_NO_TIME;/'
mutate_sleep 's/case TOUCH_WAKE_REASON_BATTERY:         return TOUCH_WAKE_PRE_BATTERY;/case TOUCH_WAKE_REASON_BATTERY:         return TOUCH_WAKE_PRE_NOT_LISTENING;/'
mutate_sleep 's/default:                                return TOUCH_WAKE_PRE_NOT_LISTENING;/default:                                return TOUCH_WAKE_PRE_ACCEPT;/'
mutate_sleep 's/if ((t->status \& TOUCH_WAKE_STATUS_READY) == 0)/if (0)/'
mutate_sleep 's/if (points == 0)/if (0)/'
mutate_sleep 's/if (points > TOUCH_WAKE_MAX_POINTS)/if (points >= TOUCH_WAKE_MAX_POINTS)/'
mutate_sleep 's/if (points > TOUCH_WAKE_MAX_POINTS)/if (points > TOUCH_WAKE_MAX_POINTS + 1)/'
mutate_sleep 's/(t->status \& TOUCH_WAKE_STATUS_LARGE) != 0 || //'
mutate_sleep 's/t->size > TOUCH_WAKE_MAX_SIZE/t->size >= TOUCH_WAKE_MAX_SIZE/'
mutate_sleep 's/ || t->size > TOUCH_WAKE_MAX_SIZE//'
# lock
mutate_sleep '/touch_wake_lock_note_wake(touch_wake_lock_t/,/^}/s/    if (l->locked)$/    if (0)/'
mutate_sleep '/touch_wake_lock_note_arm_failure(touch_wake_lock_t/,/^}/s/    if (l->locked)$/    if (0)/'
mutate_sleep 's/if (l->n == TOUCH_WAKE_LOCK_WAKES)$/if (0)/'
mutate_sleep 's/if (l->n == TOUCH_WAKE_LOCK_WAKES \&\& now_ms/if (l->n >= 1 \&\& now_ms/'
mutate_sleep 's/now_ms - l->t_ms\[0\] <= TOUCH_WAKE_LOCK_WINDOW_MS/now_ms - l->t_ms[0] < TOUCH_WAKE_LOCK_WINDOW_MS/'
mutate_sleep 's/now_ms - l->t_ms\[0\] <= TOUCH_WAKE_LOCK_WINDOW_MS/now_ms - l->t_ms[0] <= TOUCH_WAKE_LOCK_WINDOW_MS + 1/'
mutate_sleep 's/if (l->nf == TOUCH_WAKE_LOCK_ARM_FAILS)$/if (0)/'
mutate_sleep 's/if (l->nf == TOUCH_WAKE_LOCK_ARM_FAILS \&\& now_ms/if (l->nf >= 1 \&\& now_ms/'
mutate_sleep 's/now_ms - l->f_ms\[0\] <= TOUCH_WAKE_LOCK_ARM_WINDOW_MS/now_ms - l->f_ms[0] < TOUCH_WAKE_LOCK_ARM_WINDOW_MS/'
mutate_sleep 's/now_ms - l->f_ms\[0\] <= TOUCH_WAKE_LOCK_ARM_WINDOW_MS/now_ms - l->f_ms[0] <= TOUCH_WAKE_LOCK_ARM_WINDOW_MS + 1/'
mutate_sleep 's/now_ms - l->f_ms\[0\] <= TOUCH_WAKE_LOCK_ARM_WINDOW_MS/1/'
mutate_sleep '/touch_wake_lock_release(touch_wake_lock_t/,/^}/s/    l->locked = false;/    ;/'
mutate_sleep '/touch_wake_lock_release(touch_wake_lock_t/,/^}/s/    l->n = 0;/    ;/'
mutate_sleep '/touch_wake_lock_release(touch_wake_lock_t/,/^}/s/    l->n = 0;/    l->n = 0; l->nf = 0;/'

# ---- touch_window.c (lot 3): the delays, the cap, the noise of a refresh, what the window offers
build_window() {    # build_window <window.c> <out>
    ${CC:-gcc} $cc_opts -I"$comp/include" "$here/test_touch_window.c" "$1" -o "$2"
}
build_window "$comp/touch_window.c" "$tmp/wref"
"$tmp/wref" > /dev/null
mutate_window() {
    n=$((n + 1))
    sed -e "$1" "$comp/touch_window.c" > "$tmp/w.c"
    if cmp -s "$tmp/w.c" "$comp/touch_window.c"; then
        echo "window mutation $n changes nothing: $1"; missed=$((missed + 1)); return
    fi
    if build_window "$tmp/w.c" "$tmp/wm" 2> "$tmp/w.err" && "$tmp/wm" > /dev/null 2>&1; then
        echo "window mutation $n NOT caught: $1"; missed=$((missed + 1))
    fi
}
# what it offers
mutate_window 's/            return TOUCH_WINDOW_OFFER_WIFI_ON_DEMAND;/            return TOUCH_WINDOW_OFFER_WIFI_ON_DEMAND | 0x02u;/'
mutate_window 's/            return TOUCH_WINDOW_OFFER_WIFI_ON_DEMAND;/            return 0;/'
mutate_window 's/            return 0;$/            return TOUCH_WINDOW_OFFER_WIFI_ON_DEMAND;/'
# open
mutate_window 's/if (idle_ms < TOUCH_WINDOW_IDLE_MS_MIN)/if (0)/'
mutate_window 's/if (idle_ms < TOUCH_WINDOW_IDLE_MS_MIN)/if (idle_ms <= TOUCH_WINDOW_IDLE_MS_MIN)/'
mutate_window 's/if (max_ms < idle_ms)/if (0)/'
mutate_window 's/if (max_ms < idle_ms)/if (max_ms <= idle_ms)/'
mutate_window 's/max_ms = idle_ms > TOUCH_WINDOW_MAX_MS_DEFAULT ? idle_ms : TOUCH_WINDOW_MAX_MS_DEFAULT;/max_ms = TOUCH_WINDOW_MAX_MS_DEFAULT;/'
mutate_window 's/    w->last_touch_ms = now_ms;$/    w->last_touch_ms = 0;/'
mutate_window 's/    w->start_ms = now_ms;/    w->start_ms = 0;/'
mutate_window 's/    w->touches = 0;/    ;/'
mutate_window 's/    w->ignored = 0;/    ;/'
# touch
mutate_window 's/    if (refreshing)$/    if (0)/'
mutate_window 's/        w->ignored++;/        ;/'
mutate_window 's/    if (now_ms > w->last_touch_ms)/    if (1)/'
mutate_window 's/    w->touches++;/    ;/'
# state
mutate_window 's/now_ms - w->start_ms >= (int64_t)w->max_ms)/now_ms - w->start_ms > (int64_t)w->max_ms)/'
mutate_window 's/now_ms - w->last_touch_ms >= (int64_t)w->idle_ms)/now_ms - w->last_touch_ms > (int64_t)w->idle_ms)/'
mutate_window 's/        return TOUCH_WINDOW_END_MAX;/        return TOUCH_WINDOW_END_IDLE;/'
mutate_window 's/    if (now_ms - w->start_ms >= (int64_t)w->max_ms)/    if (0)/'
mutate_window 's/    if (now_ms < w->start_ms)$/    if (0)/'
# remaining
mutate_window 's/until_idle < until_max ? until_idle : until_max/until_idle > until_max ? until_idle : until_max/'
mutate_window 's/(int64_t)w->max_ms - (now_ms - w->start_ms)/(int64_t)w->max_ms/'
mutate_window 's/(int64_t)w->idle_ms - (now_ms - w->last_touch_ms)/(int64_t)w->idle_ms/'

echo "$n mutations, $missed not caught"
[ "$missed" -eq 0 ]
