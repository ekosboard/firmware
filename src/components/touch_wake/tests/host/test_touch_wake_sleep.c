/* Host test of touch_wake_sleep.c: the plan of a sleep (arm or not, the timer cut at the next bound of the ranges), what woke the board, the
 * time left of the timer, the pre-filter, the lock, and the whole of it replayed on the loop of the power manager over a few days with a
 * touch every few minutes. No ESP-IDF. Timezones are POSIX strings so that the test needs no tzdata. */
#define _GNU_SOURCE
#include "touch_wake_sleep.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("  FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define TZ_UTC      "UTC0"
#define TZ_PARIS    "CET-1CEST,M3.5.0,M10.5.0/3"
#define TZ_KOLKATA  "IST-5:30"

static void set_tz(const char *tz)
{
    setenv("TZ", tz, 1);
    tzset();
}

static time_t local(int y, int mo, int d, int h, int mi, int s)
{
    struct tm tm = { .tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_hour = h, .tm_min = mi, .tm_sec = s, .tm_isdst = -1 };
    return mktime(&tm);
}

static touch_wake_env_t env_ok(void)
{
    touch_wake_env_t e = { .available = true, .touch_ok = true, .battery_ok = true, .time_valid = true };
    return e;
}

/* a configuration: on, one range every day (or on the given days) */
static touch_wake_cfg_t cfg1(uint16_t start, uint16_t end, uint8_t days)
{
    touch_wake_cfg_t c;
    touch_wake_cfg_default(&c);
    c.enabled = true;
    c.count = 1;
    c.ranges[0].start = start;
    c.ranges[0].end = end;
    c.ranges[0].days = days;
    return c;
}

#define H(h, m)     ((uint16_t)((h) * 60 + (m)))
#define HOUR_MS     3600000u

/* ------------------------------------------------------------------------------------------------------ the plan */

static void test_plan_basic(void)
{
    set_tz(TZ_UTC);
    touch_wake_sleep_plan_t p;
    touch_wake_env_t env = env_ok();
    touch_wake_cfg_t c = cfg1(H(8, 0), H(12, 0), 0);
    const time_t t0900 = local(2026, 12, 23, 9, 0, 0);          /* a Wednesday, in the range */

    /* in the range, the end is 3 h away, the timer is 1 h: nothing to cut */
    touch_wake_sleep_plan(&c, &env, t0900, HOUR_MS, false, &p);
    CHECK(p.arm && !p.capped && !p.locked && p.timer_ms == HOUR_MS && p.reason == TOUCH_WAKE_REASON_NONE, "in range, long bound");

    /* the same with a timer of 5 h: it ends 2 h after the range does: cut at the bound plus the margin */
    touch_wake_sleep_plan(&c, &env, t0900, 5 * HOUR_MS, false, &p);
    CHECK(p.arm && p.capped && p.timer_ms == 3 * HOUR_MS + TOUCH_WAKE_BOUND_MARGIN_MS, "cut at the end of the range: %u", p.timer_ms);

    /* "never" (the biggest timer): cut too */
    touch_wake_sleep_plan(&c, &env, t0900, 0x7FFFFFFFu, false, &p);
    CHECK(p.arm && p.capped && p.timer_ms == 3 * HOUR_MS + TOUCH_WAKE_BOUND_MARGIN_MS, "never is cut");

    /* outside the range: it does not listen, and it wakes for the start */
    const time_t t0700 = local(2026, 12, 23, 7, 0, 0);
    touch_wake_sleep_plan(&c, &env, t0700, 5 * HOUR_MS, false, &p);
    CHECK(!p.arm && p.capped && p.timer_ms == HOUR_MS + TOUCH_WAKE_BOUND_MARGIN_MS && p.reason == TOUCH_WAKE_REASON_OUTSIDE_RANGE,
          "outside: wake for the start %u", p.timer_ms);

    /* one second before the bound: the margin makes 2 s */
    touch_wake_sleep_plan(&c, &env, local(2026, 12, 23, 11, 59, 59), 5 * HOUR_MS, false, &p);
    CHECK(p.capped && p.timer_ms == 1000 + TOUCH_WAKE_BOUND_MARGIN_MS, "one second left: %u", p.timer_ms);

    /* a range that covers the whole day never changes: no cut */
    c = cfg1(H(0, 0), 1440, 0);
    touch_wake_sleep_plan(&c, &env, t0900, 0x7FFFFFFFu, false, &p);
    CHECK(p.arm && !p.capped && p.timer_ms == 0x7FFFFFFFu, "all day: nothing to cut");
}

static void test_plan_slack(void)
{
    set_tz(TZ_UTC);
    touch_wake_sleep_plan_t p;
    touch_wake_env_t env = env_ok();
    touch_wake_cfg_t c = cfg1(H(8, 0), H(12, 0), 0);
    const time_t now = local(2026, 12, 23, 11, 59, 30);         /* the range ends in 30 s: the cut would be at 31 000 ms */

    /* the bound is left to the timer wake-up when it is less than the slack before it: strictly more than 60 s to cut */
    touch_wake_sleep_plan(&c, &env, now, 31000 + TOUCH_WAKE_BOUND_SLACK_MS, false, &p);
    CHECK(!p.capped && p.timer_ms == 31000 + TOUCH_WAKE_BOUND_SLACK_MS, "exactly the slack: left to the timer");
    touch_wake_sleep_plan(&c, &env, now, 31000 + TOUCH_WAKE_BOUND_SLACK_MS + 1, false, &p);
    CHECK(p.capped && p.timer_ms == 31000, "one ms more than the slack: cut at 31 s, got %u", p.timer_ms);
    touch_wake_sleep_plan(&c, &env, now, 60000, false, &p);
    CHECK(!p.capped && p.timer_ms == 60000, "a cycle of 60 s is never cut");
    touch_wake_sleep_plan(&c, &env, now, 0, false, &p);
    CHECK(!p.capped && p.timer_ms == 0, "a timer of 0 stays 0");
}

static void test_plan_not_listening(void)
{
    set_tz(TZ_UTC);
    touch_wake_sleep_plan_t p;
    touch_wake_cfg_t c = cfg1(H(8, 0), H(12, 0), 0);
    const time_t t0900 = local(2026, 12, 23, 9, 0, 0);

    touch_wake_env_t env = env_ok();
    env.touch_ok = false;       /* a controller that failed is tried again at every sleep */
    touch_wake_sleep_plan(&c, &env, t0900, 5 * HOUR_MS, false, &p);
    CHECK(p.arm && p.reason == TOUCH_WAKE_REASON_NONE, "touch_ok is not looked at");

    env = env_ok(); env.battery_ok = false;
    touch_wake_sleep_plan(&c, &env, t0900, 5 * HOUR_MS, false, &p);
    CHECK(!p.arm && !p.capped && p.timer_ms == 5 * HOUR_MS && p.reason == TOUCH_WAKE_REASON_BATTERY, "battery: no arm, no cut");

    env = env_ok(); env.time_valid = false;
    touch_wake_sleep_plan(&c, &env, t0900, 5 * HOUR_MS, false, &p);
    CHECK(!p.arm && !p.capped && p.timer_ms == 5 * HOUR_MS && p.reason == TOUCH_WAKE_REASON_NO_TIME, "no time: no arm, no cut");

    env = env_ok(); env.available = false;
    touch_wake_sleep_plan(&c, &env, t0900, 5 * HOUR_MS, false, &p);
    CHECK(!p.arm && !p.capped && p.timer_ms == 5 * HOUR_MS && p.reason == TOUCH_WAKE_REASON_NONE, "no controller: nothing");

    env = env_ok();
    c.enabled = false;
    touch_wake_sleep_plan(&c, &env, t0900, 5 * HOUR_MS, false, &p);
    CHECK(!p.arm && !p.capped && p.timer_ms == 5 * HOUR_MS && p.reason == TOUCH_WAKE_REASON_NONE, "option off: nothing");

    touch_wake_cfg_default(&c);
    touch_wake_sleep_plan(&c, &env, t0900, 5 * HOUR_MS, false, &p);
    CHECK(!p.arm && !p.capped && p.timer_ms == 5 * HOUR_MS, "default setting: nothing");

    touch_wake_sleep_plan(NULL, &env, t0900, 7, false, &p);
    CHECK(!p.arm && p.timer_ms == 7, "NULL cfg");
    c = cfg1(H(8, 0), H(12, 0), 0);
    touch_wake_sleep_plan(&c, NULL, t0900, 7, false, &p);
    CHECK(!p.arm && p.timer_ms == 7, "NULL env");
}

static void test_plan_locked(void)
{
    set_tz(TZ_UTC);
    touch_wake_sleep_plan_t p;
    touch_wake_env_t env = env_ok();
    touch_wake_cfg_t c = cfg1(H(8, 0), H(12, 0), 0);

    /* in the range: the lock holds the listening back, and no bound is worth a wake-up */
    touch_wake_sleep_plan(&c, &env, local(2026, 12, 23, 9, 0, 0), 5 * HOUR_MS, true, &p);
    CHECK(!p.arm && p.locked && !p.capped && p.timer_ms == 5 * HOUR_MS, "locked in range");

    /* outside the range the lock took nothing away */
    touch_wake_sleep_plan(&c, &env, local(2026, 12, 23, 7, 0, 0), 5 * HOUR_MS, true, &p);
    CHECK(!p.arm && !p.locked && !p.capped && p.timer_ms == 5 * HOUR_MS, "locked outside the range");
}

static void test_plan_days(void)
{
    set_tz(TZ_UTC);
    touch_wake_sleep_plan_t p;
    touch_wake_env_t env = env_ok();
    /* 22:00 -> 02:00 on mondays and fridays (bit 0 and 4) */
    touch_wake_cfg_t c = cfg1(H(22, 0), H(2, 0), 0x01 | 0x10);
    /* 2026-12-21 is a monday. At monday 23:00 it listens; the range ends tuesday 02:00, 3 h later */
    touch_wake_sleep_plan(&c, &env, local(2026, 12, 21, 23, 0, 0), 10 * HOUR_MS, false, &p);
    CHECK(p.arm && p.capped && p.timer_ms == 3 * HOUR_MS + 1000, "monday night: %u", p.timer_ms);
    /* tuesday 23:00: not a listed day. The next start is friday 22:00 */
    touch_wake_sleep_plan(&c, &env, local(2026, 12, 22, 23, 0, 0), 0x7FFFFFFFu, false, &p);
    CHECK(!p.arm && p.capped, "tuesday night");
    const uint64_t want = (uint64_t)(local(2026, 12, 25, 22, 0, 0) - local(2026, 12, 22, 23, 0, 0)) * 1000 + 1000;
    CHECK(p.timer_ms == want, "to friday 22:00: %u, want %llu", p.timer_ms, (unsigned long long)want);
}

/* After the cut the board has crossed the bound; before it, nothing changed: walked minute by minute on random settings */
static void test_plan_property(void)
{
    static const char *zones[] = { TZ_UTC, TZ_KOLKATA, TZ_PARIS };
    srand(2301);
    int cuts = 0;
    for (int iter = 0; iter < 3000; iter++)
    {
        set_tz(zones[iter % 3]);
        touch_wake_cfg_t c;
        touch_wake_cfg_default(&c);
        c.enabled = true;
        c.count = (uint8_t)(1 + rand() % 3);
        for (int i = 0; i < c.count; i++)
        {
            uint16_t s = (uint16_t)(rand() % 1440), e;
            do e = (uint16_t)(1 + rand() % 1440); while (e == s);
            c.ranges[i].start = s;
            c.ranges[i].end = e;
            c.ranges[i].days = (rand() % 3 == 0) ? 0 : (uint8_t)(1 + rand() % 127);
        }
        /* a week of January: no change of time in the zones above */
        const time_t now = local(2027, 1, 4, 0, 0, 0) + rand() % (7 * 86400);
        touch_wake_env_t env = env_ok();
        touch_wake_sleep_plan_t p;
        const uint32_t timer = 1000u * (uint32_t)(rand() % 40000);
        touch_wake_sleep_plan(&c, &env, now, timer, false, &p);
        const bool open_now = touch_wake_ranges_open(&c, now);
        CHECK(p.arm == open_now, "arm == open now");
        CHECK(p.timer_ms <= timer, "never later than asked");
        if (!p.capped)
        {
            CHECK(p.timer_ms == timer, "not cut: unchanged");
            continue;
        }
        cuts++;
        /* until one second before the cut the state is the one of now (whole minutes walked, plus the last second) */
        const time_t last = now + (time_t)((p.timer_ms - TOUCH_WAKE_BOUND_MARGIN_MS) / 1000);   /* the bound itself */
        for (time_t t = now; t < last; t += 30)
            if (touch_wake_ranges_open(&c, t) != open_now) { CHECK(0, "changed before the bound at +%lld s", (long long)(t - now)); break; }
        CHECK(touch_wake_ranges_open(&c, last) != open_now, "changed at the bound, iter %d", iter);
        /* the board wakes the margin after the bound, so the clock has crossed it whatever the fraction of second */
        CHECK(touch_wake_ranges_open(&c, now + (time_t)(p.timer_ms / 1000)) != open_now, "state after the wake, iter %d", iter);
    }
    CHECK(cuts > 500, "the property test cut %d times, expected many", cuts);
}

/* ------------------------------------------------------------------------------------------------------ what woke the board */

/* written the other way round (a table of what is expected, not the code under test) */
static touch_wake_wake_t classify_ref(bool armed, bool capped, bool timer, bool gpio, bool refused, bool button, bool intl)
{
    touch_wake_wake_t r = TOUCH_WAKE_WAKE_OTHER;
    if (!button)
    {
        if (armed && gpio)
            r = TOUCH_WAKE_WAKE_TOUCH;
        else if (armed && refused && intl)
            r = TOUCH_WAKE_WAKE_TOUCH;
        else if (capped && timer && !gpio && !refused)
            r = TOUCH_WAKE_WAKE_BOUND;
    }
    return r;
}

static void test_classify(void)
{
    int touch = 0, bound = 0, other = 0;
    for (unsigned m = 0; m < 128; m++)
    {
        const bool a = m & 1, cp = m & 2, ti = m & 4, gp = m & 8, rf = m & 16, bt = m & 32, il = m & 64;
        const touch_wake_wake_t got = touch_wake_classify(a, cp, ti, gp, rf, bt, il);
        CHECK(got == classify_ref(a, cp, ti, gp, rf, bt, il), "classify %u", m);
        touch += got == TOUCH_WAKE_WAKE_TOUCH; bound += got == TOUCH_WAKE_WAKE_BOUND; other += got == TOUCH_WAKE_WAKE_OTHER;
    }
    CHECK(touch > 0 && bound > 0 && other > 0, "every kind occurs: %d %d %d", touch, bound, other);

    /* the cases that matter */
    CHECK(touch_wake_classify(true, false, false, true, false, false, true) == TOUCH_WAKE_WAKE_TOUCH, "gpio, armed, no button: touch");
    CHECK(touch_wake_classify(true, false, false, true, false, true, true) == TOUCH_WAKE_WAKE_OTHER, "a button wins");
    CHECK(touch_wake_classify(false, false, false, true, false, false, false) == TOUCH_WAKE_WAKE_OTHER, "not armed: the button released already");
    CHECK(touch_wake_classify(true, false, true, false, true, false, true) == TOUCH_WAKE_WAKE_TOUCH, "refused with INT low: touch");
    CHECK(touch_wake_classify(true, false, true, false, true, false, false) == TOUCH_WAKE_WAKE_OTHER, "refused with INT high: a timer");
    CHECK(touch_wake_classify(true, true, true, false, false, false, false) == TOUCH_WAKE_WAKE_BOUND, "capped timer: bound");
    CHECK(touch_wake_classify(true, false, true, false, false, false, false) == TOUCH_WAKE_WAKE_OTHER, "uncut timer: the cycle");
    CHECK(touch_wake_classify(true, true, true, true, false, false, true) == TOUCH_WAKE_WAKE_TOUCH, "timer and touch together: touch");
}

static void test_rest(void)
{
    uint32_t r = 7;
    CHECK(touch_wake_rest(1000, 0, &r) && r == 1000, "nothing elapsed");
    CHECK(touch_wake_rest(1000, 950, &r) && r == 50, "50 ms left is still a sleep");
    r = 7;
    CHECK(!touch_wake_rest(1000, 951, &r) && r == 7, "49 ms left: the timer has ended, rest untouched");
    CHECK(!touch_wake_rest(1000, 1000, &r), "all elapsed");
    CHECK(!touch_wake_rest(1000, 5000, &r), "more than elapsed");
    CHECK(touch_wake_rest(1000, -40, &r) && r == 1000, "a negative time counts as none");
    CHECK(!touch_wake_rest(0, 0, &r), "a timer of 0 has ended");
    CHECK(touch_wake_rest(0x7FFFFFFFu, 3000, &r) && r == 0x7FFFFFFFu - 3000, "the biggest timer");
    CHECK(touch_wake_rest(0xFFFFFFFFu, 1, &r) && r == 0xFFFFFFFEu, "no overflow at 2^32");
    CHECK(!touch_wake_rest(10, INT64_MAX, &r), "a huge elapsed time");
}

/* ------------------------------------------------------------------------------------------------------ the pre-filter */

static touch_wake_decision_t dec(bool active, touch_wake_reason_t reason)
{
    touch_wake_decision_t d = { .active = active, .reason = reason };
    return d;
}

static touch_wake_touch_t touch(bool ok, uint8_t status, uint16_t size)
{
    touch_wake_touch_t t = { .read_ok = ok, .status = status, .size = size };
    return t;
}

static void test_prefilter(void)
{
    const touch_wake_decision_t on = dec(true, TOUCH_WAKE_REASON_NONE);
    touch_wake_touch_t t;

    t = touch(true, 0x81, 30);
    CHECK(touch_wake_prefilter(&t, &on) == TOUCH_WAKE_PRE_ACCEPT, "a finger");
    t = touch(true, 0x82, 30);
    CHECK(touch_wake_prefilter(&t, &on) == TOUCH_WAKE_PRE_ACCEPT, "two fingers");
    t = touch(true, 0x81, 78);
    CHECK(touch_wake_prefilter(&t, &on) == TOUCH_WAKE_PRE_ACCEPT, "the biggest finger of lot 0");
    t = touch(true, 0x81, TOUCH_WAKE_MAX_SIZE);
    CHECK(touch_wake_prefilter(&t, &on) == TOUCH_WAKE_PRE_ACCEPT, "the size limit itself passes");
    t = touch(true, 0x81, TOUCH_WAKE_MAX_SIZE + 1);
    CHECK(touch_wake_prefilter(&t, &on) == TOUCH_WAKE_PRE_LARGE, "one more is a palm");
    t = touch(true, 0x81 | TOUCH_WAKE_STATUS_LARGE, 20);
    CHECK(touch_wake_prefilter(&t, &on) == TOUCH_WAKE_PRE_LARGE, "the large-area flag");
    t = touch(true, 0x83, 20);
    CHECK(touch_wake_prefilter(&t, &on) == TOUCH_WAKE_PRE_TOO_MANY, "three points");
    t = touch(true, 0x85, 20);
    CHECK(touch_wake_prefilter(&t, &on) == TOUCH_WAKE_PRE_TOO_MANY, "five points");
    t = touch(true, 0x8F, 20);
    CHECK(touch_wake_prefilter(&t, &on) == TOUCH_WAKE_PRE_TOO_MANY, "a count the controller cannot give");
    t = touch(true, 0x80, 0);
    CHECK(touch_wake_prefilter(&t, &on) == TOUCH_WAKE_PRE_NO_POINT, "data ready, no point (6 of 95 wake-ups in lot 0)");
    t = touch(true, 0x01, 20);
    CHECK(touch_wake_prefilter(&t, &on) == TOUCH_WAKE_PRE_NO_DATA, "a point but not ready");
    t = touch(true, 0x00, 0);
    CHECK(touch_wake_prefilter(&t, &on) == TOUCH_WAKE_PRE_NO_DATA, "nothing");
    t = touch(false, 0x81, 20);
    CHECK(touch_wake_prefilter(&t, &on) == TOUCH_WAKE_PRE_I2C_ERROR, "the read failed");
    CHECK(touch_wake_prefilter(NULL, &on) == TOUCH_WAKE_PRE_I2C_ERROR, "NULL touch");
    t = touch(true, 0x81, 20);
    CHECK(touch_wake_prefilter(&t, NULL) == TOUCH_WAKE_PRE_I2C_ERROR, "NULL decision");

    /* the decision comes before what the controller saw, a failed read before everything */
    const touch_wake_decision_t out = dec(false, TOUCH_WAKE_REASON_OUTSIDE_RANGE);
    CHECK(touch_wake_prefilter(&t, &out) == TOUCH_WAKE_PRE_OUTSIDE_RANGE, "range closed");
    CHECK(touch_wake_prefilter(&t, &(touch_wake_decision_t){ false, TOUCH_WAKE_REASON_NO_TIME }) == TOUCH_WAKE_PRE_NO_TIME, "no time");
    CHECK(touch_wake_prefilter(&t, &(touch_wake_decision_t){ false, TOUCH_WAKE_REASON_BATTERY }) == TOUCH_WAKE_PRE_BATTERY, "battery");
    CHECK(touch_wake_prefilter(&t, &(touch_wake_decision_t){ false, TOUCH_WAKE_REASON_NONE }) == TOUCH_WAKE_PRE_NOT_LISTENING, "off");
    CHECK(touch_wake_prefilter(&t, &(touch_wake_decision_t){ false, TOUCH_WAKE_REASON_TOUCH_ERROR }) == TOUCH_WAKE_PRE_NOT_LISTENING, "touch error");
    t = touch(false, 0x81, 20);
    CHECK(touch_wake_prefilter(&t, &out) == TOUCH_WAKE_PRE_I2C_ERROR, "a failed read first");

    /* every verdict has a text, and they differ */
    const char *seen[16];
    int n = 0;
    for (int v = TOUCH_WAKE_PRE_ACCEPT; v <= TOUCH_WAKE_PRE_LARGE; v++)
    {
        const char *s = touch_wake_pre_str((touch_wake_pre_t)v);
        CHECK(s != NULL && s[0] != '\0' && strcmp(s, "?") != 0, "text of %d", v);
        for (int i = 0; i < n; i++)
            CHECK(strcmp(seen[i], s) != 0, "two verdicts say '%s'", s);
        seen[n++] = s;
    }
    CHECK(strcmp(touch_wake_pre_str((touch_wake_pre_t)99), "?") == 0, "unknown verdict");
}

/* ------------------------------------------------------------------------------------------------------ the lock */

static void test_lock(void)
{
    const int N = TOUCH_WAKE_LOCK_WAKES;
    touch_wake_lock_t l;
    touch_wake_lock_init(&l);
    CHECK(!touch_wake_lock_is_locked(&l) && !touch_wake_lock_is_locked(NULL), "starts free");

    /* a chatter: N wake-ups 150 ms apart lock at the last one (a finger held 10 s gave 8 wake-ups in 1.6 s in lot 0: that is the arming's business) */
    int64_t t = 1000000;
    for (int i = 0; i < N - 1; i++, t += 150)
        CHECK(!touch_wake_lock_note_wake(&l, t), "wake %d does not lock", i);
    CHECK(touch_wake_lock_note_wake(&l, t) && touch_wake_lock_is_locked(&l), "the last of %d locks", N);
    CHECK(!touch_wake_lock_note_wake(&l, t + 10), "already locked: no second news");
    CHECK(!touch_wake_lock_note_arm_failure(&l, t + 20), "already locked: arm failure is no news either");
    touch_wake_lock_release(&l);
    CHECK(!touch_wake_lock_is_locked(&l), "released by a timer or button wake-up");
    for (int i = 0; i < N - 1; i++)
        CHECK(!touch_wake_lock_note_wake(&l, t + 1000 + i * 10), "after the release the history is empty: wake %d", i);

    /* N in exactly the window lock, in the window + 1 ms do not */
    const int64_t step = TOUCH_WAKE_LOCK_WINDOW_MS / (N - 1);                   /* 10000 / 15 = 666 */
    touch_wake_lock_init(&l);
    for (int i = 0; i < N - 1; i++)
        touch_wake_lock_note_wake(&l, 5000 + i * step);
    const int64_t last = 5000 + (N - 2) * step;
    CHECK(touch_wake_lock_note_wake(&l, 5000 + TOUCH_WAKE_LOCK_WINDOW_MS), "N in exactly the window: locks (last of the first at +%lld)", (long long)(last - 5000));
    touch_wake_lock_init(&l);
    for (int i = 0; i < N - 1; i++)
        touch_wake_lock_note_wake(&l, 5000 + i * step);
    CHECK(!touch_wake_lock_note_wake(&l, 5000 + TOUCH_WAKE_LOCK_WINDOW_MS + 1), "one ms more than the window: does not");
    /* and the window slides: the oldest one has gone, the next wake-up makes N within exactly the window again */
    CHECK(touch_wake_lock_note_wake(&l, 5000 + step + TOUCH_WAKE_LOCK_WINDOW_MS), "the window slides");

    /* taps: three wake-ups every 2.5 s (a tap gives one to three) never lock */
    touch_wake_lock_init(&l);
    for (int i = 0; i < 3000; i++)
        CHECK(!touch_wake_lock_note_wake(&l, 100000 + (int64_t)(i / 3) * 2500 + (i % 3) * 40), "taps (%d)", i);
    CHECK(!touch_wake_lock_is_locked(&l), "still free after 1000 taps");

    /* a noisy line every 100 ms locks in 1.6 s */
    touch_wake_lock_init(&l);
    int n = 0;
    for (int64_t now = 0; !touch_wake_lock_is_locked(&l) && n < 1000; now += 100, n++)
        touch_wake_lock_note_wake(&l, now);
    CHECK(n == N, "a wake-up every 100 ms locks at the %dth, got %d", N, n);

    /* three refusals to arm within a minute lock, whatever happens in between (the arming succeeds now and then with a finger that stays:
     * on the desk board a held finger gave refusals at 3 s, 6 s, 10 s ... with a success between each, and never locked when a success set the count
     * back to zero) */
    const int64_t W = TOUCH_WAKE_LOCK_ARM_WINDOW_MS;
    touch_wake_lock_init(&l);
    CHECK(!touch_wake_lock_note_arm_failure(&l, 100000) && !touch_wake_lock_note_arm_failure(&l, 106000), "two refusals");
    CHECK(touch_wake_lock_note_arm_failure(&l, 112000) && touch_wake_lock_is_locked(&l), "the third within a minute locks, successes or not between");
    CHECK(!touch_wake_lock_note_arm_failure(&l, 112500), "a fourth is no news");
    touch_wake_lock_release(&l);
    CHECK(!touch_wake_lock_is_locked(&l), "released");
    /* the refusals are remembered across a timer wake-up: 45 s later the first try that fails locks at once (3 within the minute: 106, 112, 157) */
    CHECK(touch_wake_lock_note_arm_failure(&l, 157000) && touch_wake_lock_is_locked(&l), "an object that stays is given up at the first try of the next cycle");
    touch_wake_lock_release(&l);
    /* ... and forgotten by themselves: 157 s, then 218 s (the oldest of the last three, 112 s, is older than a minute) does not lock; the next one does */
    CHECK(!touch_wake_lock_note_arm_failure(&l, 218000), "the oldest refusal is more than a minute old");
    CHECK(touch_wake_lock_note_arm_failure(&l, 222000) == (222000 - 157000 <= W), "157, 218, 222: the last three span 65 s, no lock");
    touch_wake_lock_release(&l);

    /* the edge of the window */
    touch_wake_lock_init(&l);
    touch_wake_lock_note_arm_failure(&l, 0);
    touch_wake_lock_note_arm_failure(&l, 30000);
    CHECK(touch_wake_lock_note_arm_failure(&l, W) && touch_wake_lock_is_locked(&l), "three in exactly the window lock");
    touch_wake_lock_init(&l);
    touch_wake_lock_note_arm_failure(&l, 0);
    touch_wake_lock_note_arm_failure(&l, 30000);
    CHECK(!touch_wake_lock_note_arm_failure(&l, W + 1) && !touch_wake_lock_is_locked(&l), "one ms more: no lock");

    /* a refusal every five minutes never locks */
    touch_wake_lock_init(&l);
    for (int i = 0; i < 1000; i++)
        CHECK(!touch_wake_lock_note_arm_failure(&l, (int64_t)i * 300000), "slow refusals do not lock (%d)", i);

    /* the release forgets the touch wake-ups, not the refusals */
    touch_wake_lock_init(&l);
    for (int i = 0; i < N - 1; i++)
        touch_wake_lock_note_wake(&l, 1000000 + i * 10);
    touch_wake_lock_note_arm_failure(&l, 1000000);
    touch_wake_lock_release(&l);
    CHECK(!touch_wake_lock_note_wake(&l, 1000500), "the wake-ups were forgotten by the release");
    touch_wake_lock_note_arm_failure(&l, 1010000);
    CHECK(touch_wake_lock_note_arm_failure(&l, 1020000), "the refusal before the release still counts");

    /* no overflow of the counters */
    touch_wake_lock_init(&l);
    for (int i = 0; i < 1000; i++)
        touch_wake_lock_note_arm_failure(&l, 5000000 + i);
    CHECK(touch_wake_lock_is_locked(&l), "locked after a thousand refusals");
}

/* ------------------------------------------------------------------------------------------------------ the loop of the power manager, replayed */

/* The power manager's loop (power_manager_task.c) with a clock in milliseconds: a plan, a sleep that ends at the timer or at the next touch,
 * the classification, the pre-filter, the lock, the time left. The touches are given in advance. The checks are about what the user sees:
 * a touch inside a range wakes the board, a touch outside does not, and the timer asked for ends when it should, bound wakes or not. */
typedef struct {
    int64_t t_ms;           /* when (epoch ms) */
    uint8_t status;         /* what the controller reads at the wake-up */
    uint16_t size;
} sim_touch_t;

typedef struct {
    int64_t now_ms;
    touch_wake_cfg_t cfg;
    touch_wake_env_t env;
    touch_wake_lock_t lock;
    const sim_touch_t *touches;
    int n_touches, next_touch;
    int woke_total, accepted, rejected[16], bound_wakes, real_wakes;
    int64_t stuck_from_ms, stuck_until_ms;      /* INT is active (a finger resting) in this interval: arming is refused */
    int arm_refused, arm_locks;
    int64_t last_real_wake_ms;
    /* a log: what touch was served */
    int served[4096];
    int n_served;
} sim_t;

static const sim_touch_t *sim_next_touch(sim_t *s, int64_t not_before_ms)
{
    while (s->next_touch < s->n_touches && s->touches[s->next_touch].t_ms < not_before_ms)
        s->next_touch++;
    return s->next_touch < s->n_touches ? &s->touches[s->next_touch] : NULL;
}

/* one notification of the power manager: sleep `total_ms`, return at the real wake-up (the timer, or a button which the test never presses) */
static void sim_sleep(sim_t *s, uint32_t total_ms)
{
    const int64_t t0 = s->now_ms;
    uint32_t timer = total_ms;
    for (int guard = 0; guard < 10000; guard++)
    {
        touch_wake_sleep_plan_t p;
        touch_wake_sleep_plan(&s->cfg, &s->env, (time_t)(s->now_ms / 1000), timer, touch_wake_lock_is_locked(&s->lock), &p);
        if (p.arm)
        {
            if (s->now_ms >= s->stuck_from_ms && s->now_ms < s->stuck_until_ms)
            {
                s->arm_refused++;
                if (touch_wake_lock_note_arm_failure(&s->lock, s->now_ms))
                {
                    s->arm_locks++;
                    p.arm = false;
                }
                else
                    touch_wake_sleep_retry(&p);
            }
        }
        const int64_t end = s->now_ms + p.timer_ms;
        const sim_touch_t *tt = sim_next_touch(s, s->now_ms);
        const bool touched = p.arm && tt != NULL && tt->t_ms < end;
        const int64_t woke = touched ? tt->t_ms + 3 : end;              /* 3 ms to be running and to read the controller */
        touch_wake_wake_t kind = touch_wake_classify(p.arm, p.capped, !touched, touched, false, false, touched);
        s->now_ms = woke;
        if (kind == TOUCH_WAKE_WAKE_TOUCH)
        {
            const int idx = s->next_touch++;
            s->woke_total++;
            touch_wake_env_t env = s->env;
            env.touch_ok = true;
            touch_wake_decision_t d;
            touch_wake_decide(&s->cfg, &env, (time_t)(s->now_ms / 1000), &d);
            touch_wake_touch_t t = { .read_ok = true, .status = tt->status, .size = tt->size };
            touch_wake_pre_t v = touch_wake_prefilter(&t, &d);
            if (v == TOUCH_WAKE_PRE_ACCEPT)
                s->accepted++;
            else
                s->rejected[v]++;
            if (s->n_served < 4096)
                s->served[s->n_served++] = idx;
            touch_wake_lock_note_wake(&s->lock, s->now_ms);
        }
        else if (kind == TOUCH_WAKE_WAKE_BOUND)
            s->bound_wakes++;
        if (kind != TOUCH_WAKE_WAKE_OTHER)
        {
            uint32_t rest;
            if (touch_wake_rest(total_ms, s->now_ms - t0, &rest))
            {
                timer = rest;
                continue;
            }
        }
        /* the real wake-up: a timer (or one that was about to ring) */
        s->real_wakes++;
        s->last_real_wake_ms = s->now_ms;
        touch_wake_lock_release(&s->lock);
        return;
    }
    CHECK(0, "the loop never ended");
}

static void test_loop_week(const char *tz, uint32_t cycle_ms, uint32_t seed)
{
    set_tz(tz);
    srand(seed);
    /* Mon 2027-01-04 .. Sun 2027-01-10: weekdays 08:00-12:00 and 14:00-18:30, saturday 22:00 to sunday 02:00. 22 bounds in the week */
    sim_t *s = calloc(1, sizeof(*s));
    touch_wake_cfg_default(&s->cfg);
    s->cfg.enabled = true;
    s->cfg.count = 3;
    s->cfg.ranges[0] = (touch_wake_range_t){ H(8, 0), H(12, 0), 0x1F };
    s->cfg.ranges[1] = (touch_wake_range_t){ H(14, 0), H(18, 30), 0x1F };
    s->cfg.ranges[2] = (touch_wake_range_t){ H(22, 0), H(2, 0), 0x20 };
    s->env = env_ok();
    touch_wake_lock_init(&s->lock);

    const time_t week0 = local(2027, 1, 4, 0, 0, 0);
    sim_touch_t *tt = calloc(2000, sizeof(*tt));
    int n = 0;
    for (int64_t t = (int64_t)week0 * 1000 + 61000; t < ((int64_t)week0 + 7 * 86400) * 1000 && n < 2000; t += 20000 + rand() % 400000)
    {
        tt[n].t_ms = t;
        tt[n].status = 0x81;
        tt[n].size = (uint16_t)(15 + rand() % 60);
        n++;
    }
    s->touches = tt;
    s->n_touches = n;
    s->now_ms = (int64_t)week0 * 1000;

    /* the cycles: the timer asked for is `cycle_ms`, and the real wake-ups must come every `cycle_ms` exactly */
    int64_t expect = s->now_ms;
    int cycles = 0;
    while (s->now_ms < ((int64_t)week0 + 7 * 86400) * 1000 - (int64_t)cycle_ms)
    {
        const int64_t before = s->now_ms;
        sim_sleep(s, cycle_ms);
        expect = before + cycle_ms;
        /* at the end of the timer, or less than the margin before it when a touch came in the last milliseconds */
        CHECK(s->last_real_wake_ms <= expect && s->last_real_wake_ms >= expect - TOUCH_WAKE_MIN_REST_MS,
              "the real wake-up is at the end of the timer: %lld vs %lld", (long long)s->last_real_wake_ms, (long long)expect);
        cycles++;
    }
    CHECK(cycles > 5, "%d cycles", cycles);

    /* what the user sees: a touch well inside a range woke the board (accepted); a touch well outside did not wake it at all; around a
     * bound (within a minute and a second) either may happen */
    int inside = 0, outside = 0, grey = 0;
    for (int i = 0; i < n; i++)
    {
        if (tt[i].t_ms > s->now_ms)
            break;
        const time_t ts = (time_t)(tt[i].t_ms / 1000);
        const bool open_now = touch_wake_ranges_open(&s->cfg, ts);
        const bool open_before = touch_wake_ranges_open(&s->cfg, ts - 65);     /* a cycle of a minute decides a minute late at the most */
        const bool open_after = touch_wake_ranges_open(&s->cfg, ts + 65);
        bool served = false;
        for (int k = 0; k < s->n_served; k++)
            if (s->served[k] == i) { served = true; break; }
        if (open_now && open_before && open_after)
        {
            /* a lock may have held it back (several touches in 10 s: the test spaces them 20 s apart at the least, so no) */
            inside++;
            CHECK(served, "touch %d at +%lld s is inside a range and did not wake the board", i, (long long)(tt[i].t_ms / 1000 - week0));
        }
        else if (!open_now && !open_after && !open_before)
        {
            outside++;
            CHECK(!served, "touch %d at +%lld s is outside every range and woke the board", i, (long long)(tt[i].t_ms / 1000 - week0));
        }
        else
            grey++;
    }
    CHECK(inside > 20 && outside > 20, "%s: %d inside, %d outside, %d at a bound", tz, inside, outside, grey);
    CHECK(s->accepted > 20, "accepted %d", s->accepted);
    /* a touch served and rejected is a touch at a bound: never more than the grey ones */
    int rej = 0;
    for (int v = 1; v < 16; v++)
        rej += s->rejected[v];
    CHECK(rej <= grey, "rejected %d touches, only %d are at a bound", rej, grey);
    /* the wake-ups for the bounds: one per bound at the most (22 in the week), and some when the cycle is long */
    CHECK(s->bound_wakes <= 22, "%d bound wake-ups", s->bound_wakes);
    if (cycle_ms >= 6 * HOUR_MS)
        CHECK(s->bound_wakes > 0, "a long cycle needs bound wake-ups, got %d", s->bound_wakes);
    if (cycle_ms <= 60000)
        CHECK(s->bound_wakes == 0, "a cycle of a minute needs none, got %d", s->bound_wakes);
    free(tt);
    free(s);
}

static void test_loop_lock(void)
{
    set_tz(TZ_UTC);
    sim_t *s = calloc(1, sizeof(*s));
    touch_wake_cfg_default(&s->cfg);
    s->cfg.enabled = true;
    s->cfg.count = 1;
    s->cfg.ranges[0] = (touch_wake_range_t){ H(0, 0), 1440, 0 };
    s->env = env_ok();
    touch_wake_lock_init(&s->lock);

    /* a finger resting: a burst of touches every 200 ms for 10 s, 30 s into a sleep of 10 minutes */
    const int64_t base = (int64_t)local(2027, 1, 5, 12, 0, 0) * 1000;
    sim_touch_t *tt = calloc(100, sizeof(*tt));
    for (int i = 0; i < 50; i++)
    {
        tt[i].t_ms = base + 30000 + i * 200;
        tt[i].status = 0x81;
        tt[i].size = 40;
    }
    s->touches = tt;
    s->n_touches = 50;
    s->now_ms = base;
    sim_sleep(s, 600000);
    CHECK(s->woke_total == TOUCH_WAKE_LOCK_WAKES, "the burst woke the board %d times, the lock allows %d", s->woke_total, TOUCH_WAKE_LOCK_WAKES);
    CHECK(s->real_wakes == 1 && s->last_real_wake_ms == base + 600000, "the timer still ended on time");
    CHECK(!touch_wake_lock_is_locked(&s->lock), "the lock is released by the real wake-up");

    /* the next sleep listens again: a touch at its start wakes the board */
    sim_touch_t again = { .t_ms = s->now_ms + 5000, .status = 0x81, .size = 30 };
    s->touches = &again; s->n_touches = 1; s->next_touch = 0;
    s->woke_total = 0;
    sim_sleep(s, 60000);
    CHECK(s->woke_total == 1, "listening again after the lock was released");
    free(tt);
    free(s);
}

static void test_retry(void)
{
    touch_wake_sleep_plan_t p = { .arm = true, .timer_ms = 600000 };
    touch_wake_sleep_retry(&p);
    CHECK(!p.arm && p.capped && p.timer_ms == TOUCH_WAKE_ARM_RETRY_MS, "a long timer is cut to the retry delay");
    p = (touch_wake_sleep_plan_t){ .arm = true, .timer_ms = 1000 };
    touch_wake_sleep_retry(&p);
    CHECK(!p.arm && !p.capped && p.timer_ms == 1000, "a shorter timer is left alone");
    p = (touch_wake_sleep_plan_t){ .arm = true, .timer_ms = TOUCH_WAKE_ARM_RETRY_MS };
    touch_wake_sleep_retry(&p);
    CHECK(!p.arm && !p.capped && p.timer_ms == TOUCH_WAKE_ARM_RETRY_MS, "exactly the delay: left alone");
    p = (touch_wake_sleep_plan_t){ .arm = true, .capped = true, .timer_ms = 2000 };
    touch_wake_sleep_retry(&p);
    CHECK(p.capped && p.timer_ms == 2000, "an earlier bound stays a bound");
}

static void test_loop_resting_finger(void)
{
    set_tz(TZ_UTC);
    sim_t *s = calloc(1, sizeof(*s));
    touch_wake_cfg_default(&s->cfg);
    s->cfg.enabled = true;
    s->cfg.count = 1;
    s->cfg.ranges[0] = (touch_wake_range_t){ H(0, 0), 1440, 0 };
    s->env = env_ok();
    touch_wake_lock_init(&s->lock);
    const int64_t base = (int64_t)local(2027, 1, 5, 12, 0, 0) * 1000;

    /* an object put on the screen at +10 s and left there for 15 s: the first touch wakes the board, then the arming is refused three times
     * (3 s apart) and the lock holds until the timer ends; the timer ends on time */
    sim_touch_t tt = { .t_ms = base + 10000, .status = 0x81, .size = 40 };
    s->touches = &tt; s->n_touches = 1;
    s->now_ms = base;
    s->stuck_from_ms = base + 10000;
    s->stuck_until_ms = base + 25000;
    sim_sleep(s, 600000);
    CHECK(s->woke_total == 1, "one touch wake-up, got %d", s->woke_total);
    CHECK(s->arm_refused == TOUCH_WAKE_LOCK_ARM_FAILS && s->arm_locks == 1, "refused %d times, locked %d", s->arm_refused, s->arm_locks);
    CHECK(s->bound_wakes == TOUCH_WAKE_LOCK_ARM_FAILS - 1, "%d retry wake-ups", s->bound_wakes);
    CHECK(s->real_wakes == 1 && s->last_real_wake_ms == base + 600000, "the timer ended on time");

    /* a long press of 4 s: refused once, listening again 3 s later, the next tap wakes the board */
    memset(s, 0, sizeof(*s));
    touch_wake_cfg_default(&s->cfg);
    s->cfg.enabled = true;
    s->cfg.count = 1;
    s->cfg.ranges[0] = (touch_wake_range_t){ H(0, 0), 1440, 0 };
    s->env = env_ok();
    touch_wake_lock_init(&s->lock);
    sim_touch_t two[2] = { { .t_ms = base + 10000, .status = 0x81, .size = 40 }, { .t_ms = base + 60000, .status = 0x81, .size = 40 } };
    s->touches = two; s->n_touches = 2;
    s->now_ms = base;
    s->stuck_from_ms = base + 10000;
    s->stuck_until_ms = base + 14000;
    sim_sleep(s, 600000);
    CHECK(s->woke_total == 2 && s->accepted == 2, "both taps woke the board: %d", s->woke_total);
    CHECK(s->arm_refused == 2 && s->arm_locks == 0, "refused %d times, locked %d", s->arm_refused, s->arm_locks);
    CHECK(s->last_real_wake_ms == base + 600000, "the timer ended on time");
    free(s);
}

static void test_loop_no_time_or_battery(void)
{
    set_tz(TZ_UTC);
    sim_t *s = calloc(1, sizeof(*s));
    touch_wake_cfg_default(&s->cfg);
    s->cfg.enabled = true;
    s->cfg.count = 1;
    s->cfg.ranges[0] = (touch_wake_range_t){ H(0, 0), 1440, 0 };
    s->env = env_ok();
    s->env.battery_ok = false;
    touch_wake_lock_init(&s->lock);
    const int64_t base = (int64_t)local(2027, 1, 5, 12, 0, 0) * 1000;
    sim_touch_t tt = { .t_ms = base + 5000, .status = 0x81, .size = 30 };
    s->touches = &tt; s->n_touches = 1;
    s->now_ms = base;
    sim_sleep(s, 600000);
    CHECK(s->woke_total == 0 && s->real_wakes == 1, "a low battery does not listen");
    free(s);
}

int main(void)
{
    test_plan_basic();
    test_plan_slack();
    test_plan_not_listening();
    test_plan_locked();
    test_plan_days();
    test_plan_property();
    test_classify();
    test_rest();
    test_prefilter();
    test_lock();
    test_loop_week(TZ_UTC, HOUR_MS, 1);
    test_loop_week(TZ_UTC, 60000, 2);
    test_loop_week(TZ_UTC, 6 * HOUR_MS, 3);
    test_loop_week(TZ_PARIS, 300000, 4);
    test_loop_week(TZ_PARIS, 2 * HOUR_MS, 5);
    test_loop_week(TZ_KOLKATA, 600000, 6);
    test_loop_lock();
    test_retry();
    test_loop_resting_finger();
    test_loop_no_time_or_battery();
    printf("touch_wake_sleep: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
