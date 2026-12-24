/* Host test of clock_source_core.c (fw#68): the state kept in RTC memory, what the board says about its clock, and the rule
 * of POST /api/system/config/time. Pure C. Exit status 0 = every check passed. */
#include "clock_source_core.h"
#include <inttypes.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static int checks, failures;

#define CHECK(cond) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

#define T0          1797768201LL    /* 2026-12-20 12:03:21 UTC */

static clock_state_t sealed(clock_source_t s, int64_t at)
{
    clock_state_t st;
    memset(&st, 0xA5, sizeof(st));      /* what is in RTC memory before anyone writes */
    clock_state_seal(&st, s, at);
    return st;
}

/* The state lives in RTC memory, which survives the restart after an OTA update: the layout and the seal must not change
 * unless a firmware that finds the old state is fine with calling it damaged (it then reports SNTP without an age).
 * This is an independent copy of the seal, FNV-1a over the four fields, to pin both. */
static uint32_t ref_check(uint32_t magic, uint32_t source, int64_t set_epoch)
{
    uint32_t words[4] = { magic, source, (uint32_t)((uint64_t)set_epoch & 0xffffffffu), (uint32_t)((uint64_t)set_epoch >> 32) };
    uint32_t h = 2166136261u;
    for (int w = 0; w < 4; w++)
        for (int i = 0; i < 4; i++)
        {
            h ^= (words[w] >> (8 * i)) & 0xffu;
            h *= 16777619u;
        }
    return h;
}

static void test_layout(void)
{
    CHECK(sizeof(clock_state_t) == 24);
    CHECK(offsetof(clock_state_t, magic) == 0 && offsetof(clock_state_t, source) == 4);
    CHECK(offsetof(clock_state_t, set_epoch) == 8 && offsetof(clock_state_t, check) == 16);
    for (int src = 1; src <= 2; src++)
    {
        int64_t at[] = { CLOCK_VALID_MIN_S, T0, T0 + 1, 0x5a5a5a5aLL, 3000000000LL, CLOCK_EPOCH_MAX - 1 };
        for (size_t i = 0; i < sizeof(at) / sizeof(at[0]); i++)
        {
            clock_state_t st = sealed((clock_source_t)src, at[i]);
            CHECK(st.magic == 0x434c4b31u);                         /* "CLK1" */
            CHECK(st.source == (uint32_t)src && st.set_epoch == at[i]);
            CHECK(st.check == ref_check(st.magic, st.source, st.set_epoch));
            /* the same state with another magic, sealed correctly by the independent copy: refused by the magic */
            clock_state_t other = st;
            other.magic = 0x434c4b32u;
            other.check = ref_check(other.magic, other.source, other.set_epoch);
            CHECK(!clock_state_valid(&other));
            other.magic = 0;
            other.check = ref_check(other.magic, other.source, other.set_epoch);
            CHECK(!clock_state_valid(&other));
        }
    }
    clock_state_t gold = sealed(CLOCK_SOURCE_SNTP, T0);
    CHECK(gold.check == 0x72fc777eu);       /* sealed once with the first version, kept */
}

static void test_state(void)
{
    clock_state_t st = sealed(CLOCK_SOURCE_SNTP, T0);
    CHECK(clock_state_valid(&st));
    st = sealed(CLOCK_SOURCE_APP, T0);
    CHECK(clock_state_valid(&st));
    CHECK(!clock_state_valid(NULL));

    /* every bit of the 24 bytes flipped: refused (the seal covers every field) */
    for (int src = 1; src <= 2; src++)
    {
        clock_state_t ref = sealed((clock_source_t)src, T0);
        for (size_t bit = 0; bit < 8 * sizeof(ref); bit++)
        {
            clock_state_t bad = ref;
            ((unsigned char *)&bad)[bit / 8] ^= (unsigned char)(1u << (bit % 8));
            /* padding bits (if any) are not part of the state: the test only checks the bits of the fields */
            size_t off = bit / 8;
            int in_field = (off < offsetof(clock_state_t, set_epoch) + sizeof(bad.set_epoch)) ||
                           (off >= offsetof(clock_state_t, check) && off < offsetof(clock_state_t, check) + sizeof(bad.check));
            if (in_field)
                CHECK(!clock_state_valid(&bad));
        }
    }

    /* a source that is not SNTP or the app, a time that is not a clock's */
    st = sealed(CLOCK_SOURCE_NONE, T0);
    CHECK(!clock_state_valid(&st));
    st = sealed((clock_source_t)3, T0);
    CHECK(!clock_state_valid(&st));
    st = sealed((clock_source_t)0xffffffffu, T0);
    CHECK(!clock_state_valid(&st));
    st = sealed(CLOCK_SOURCE_SNTP, CLOCK_VALID_MIN_S - 1);
    CHECK(!clock_state_valid(&st));
    st = sealed(CLOCK_SOURCE_SNTP, CLOCK_VALID_MIN_S);
    CHECK(clock_state_valid(&st));
    st = sealed(CLOCK_SOURCE_SNTP, CLOCK_EPOCH_MAX - 1);
    CHECK(clock_state_valid(&st));
    st = sealed(CLOCK_SOURCE_SNTP, CLOCK_EPOCH_MAX);
    CHECK(!clock_state_valid(&st));
    st = sealed(CLOCK_SOURCE_SNTP, INT64_MIN);
    CHECK(!clock_state_valid(&st));
    st = sealed(CLOCK_SOURCE_SNTP, INT64_MAX);
    CHECK(!clock_state_valid(&st));
    st = sealed(CLOCK_SOURCE_SNTP, -1);
    CHECK(!clock_state_valid(&st));

    /* memory after a power cut: all zero, all ones, a pattern, random bytes: never a state */
    memset(&st, 0, sizeof(st));
    CHECK(!clock_state_valid(&st));
    memset(&st, 0xff, sizeof(st));
    CHECK(!clock_state_valid(&st));
    memset(&st, 0xA5, sizeof(st));
    CHECK(!clock_state_valid(&st));
    uint64_t x = 88172645463325252ull;
    int valid_garbage = 0;
    for (int i = 0; i < 200000; i++)
    {
        unsigned char *p = (unsigned char *)&st;
        for (size_t k = 0; k < sizeof(st); k++)
        {
            x ^= x << 13; x ^= x >> 7; x ^= x << 17;
            p[k] = (unsigned char)x;
        }
        valid_garbage += clock_state_valid(&st);
    }
    CHECK(valid_garbage == 0);
}

static void test_view(void)
{
    clock_state_t sntp = sealed(CLOCK_SOURCE_SNTP, T0);
    clock_state_t app = sealed(CLOCK_SOURCE_APP, T0);
    clock_state_t junk;
    memset(&junk, 0x5A, sizeof(junk));
    clock_view_t v;

    /* no valid clock: nothing, whatever sits in RTC memory */
    v = clock_view(false, &sntp, T0 + 10);
    CHECK(v.source == CLOCK_SOURCE_NONE && !v.has_age && v.age_s == 0);
    v = clock_view(false, &app, T0 + 10);
    CHECK(v.source == CLOCK_SOURCE_NONE && !v.has_age);
    v = clock_view(false, NULL, 0);
    CHECK(v.source == CLOCK_SOURCE_NONE && !v.has_age);
    v = clock_view(false, &junk, 0);
    CHECK(v.source == CLOCK_SOURCE_NONE && !v.has_age);

    /* a valid clock and a state: its source and its age */
    v = clock_view(true, &sntp, T0);
    CHECK(v.source == CLOCK_SOURCE_SNTP && v.has_age && v.age_s == 0);
    v = clock_view(true, &sntp, T0 + 312);
    CHECK(v.source == CLOCK_SOURCE_SNTP && v.has_age && v.age_s == 312);
    v = clock_view(true, &app, T0 + 5400);
    CHECK(v.source == CLOCK_SOURCE_APP && v.has_age && v.age_s == 5400);
    v = clock_view(true, &app, T0 + 86400 * 400LL);
    CHECK(v.source == CLOCK_SOURCE_APP && v.has_age && v.age_s == 86400 * 400LL);

    /* a clock behind the moment it was set (moved back): age 0, never negative */
    v = clock_view(true, &sntp, T0 - 1);
    CHECK(v.source == CLOCK_SOURCE_SNTP && v.has_age && v.age_s == 0);
    v = clock_view(true, &sntp, 0);
    CHECK(v.has_age && v.age_s == 0);
    v = clock_view(true, &sntp, INT64_MAX);
    CHECK(v.has_age && v.age_s == INT64_MAX - T0);

    /* a valid clock and no state (set before the firmware knew about sources, or the state is lost): SNTP, no age */
    v = clock_view(true, NULL, T0);
    CHECK(v.source == CLOCK_SOURCE_SNTP && !v.has_age);
    v = clock_view(true, &junk, T0);
    CHECK(v.source == CLOCK_SOURCE_SNTP && !v.has_age);
    clock_state_t zero;
    memset(&zero, 0, sizeof(zero));
    v = clock_view(true, &zero, T0);
    CHECK(v.source == CLOCK_SOURCE_SNTP && !v.has_age);
}

static void test_range(void)
{
    CHECK(clock_epoch_in_range((double)CLOCK_EPOCH_MIN));
    CHECK(!clock_epoch_in_range((double)CLOCK_EPOCH_MIN - 0.001));
    CHECK(!clock_epoch_in_range((double)CLOCK_EPOCH_MIN - 1));
    CHECK(clock_epoch_in_range((double)CLOCK_EPOCH_MIN + 0.5));
    CHECK(clock_epoch_in_range(1797768201.532));
    CHECK(clock_epoch_in_range((double)CLOCK_EPOCH_MAX - 1));
    CHECK(clock_epoch_in_range((double)CLOCK_EPOCH_MAX - 0.5));
    CHECK(!clock_epoch_in_range((double)CLOCK_EPOCH_MAX));
    CHECK(!clock_epoch_in_range((double)CLOCK_EPOCH_MAX + 1));
    CHECK(!clock_epoch_in_range(0));
    CHECK(!clock_epoch_in_range(-1));
    CHECK(!clock_epoch_in_range(-1e18));
    CHECK(!clock_epoch_in_range(1e300));
    CHECK(!clock_epoch_in_range(1797768201532.0));      /* the same instant in milliseconds */
    CHECK(!clock_epoch_in_range(NAN));
    CHECK(!clock_epoch_in_range(INFINITY));
    CHECK(!clock_epoch_in_range(-INFINITY));
    /* the limits are 2026-01-01 and 2100-01-01 UTC */
    CHECK(CLOCK_EPOCH_MIN == 1767225600LL && CLOCK_EPOCH_MAX == 4102444800LL);
    CHECK(CLOCK_EPOCH_MIN % 86400 == 0 && CLOCK_EPOCH_MAX % 86400 == 0);
    CHECK(CLOCK_EPOCH_MIN / 86400 == 20454 && CLOCK_EPOCH_MAX / 86400 == 47482);
    CHECK(CLOCK_SNTP_GUARD_S == 24 * 3600);
}

static void test_decision(void)
{
    const double good = 1797768201.5;
    clock_view_t none = { CLOCK_SOURCE_NONE, false, 0 };
    clock_view_t sntp_unknown = { CLOCK_SOURCE_SNTP, false, 0 };
    clock_view_t sntp0 = { CLOCK_SOURCE_SNTP, true, 0 };
    clock_view_t sntp_5min = { CLOCK_SOURCE_SNTP, true, 312 };
    clock_view_t sntp_edge_below = { CLOCK_SOURCE_SNTP, true, 86399 };
    clock_view_t sntp_edge = { CLOCK_SOURCE_SNTP, true, 86400 };
    clock_view_t sntp_old = { CLOCK_SOURCE_SNTP, true, 86400LL * 30 };
    clock_view_t app0 = { CLOCK_SOURCE_APP, true, 0 };
    clock_view_t app_old = { CLOCK_SOURCE_APP, true, 86400LL * 400 };

    /* a valid request */
    CHECK(clock_decide_app_set(&none, good) == CLOCK_SET_APPLY);
    CHECK(clock_decide_app_set(&sntp_unknown, good) == CLOCK_SET_APPLY);        /* SNTP, age unknown: no guard */
    CHECK(clock_decide_app_set(&sntp0, good) == CLOCK_SET_IGNORED_SNTP_RECENT);
    CHECK(clock_decide_app_set(&sntp_5min, good) == CLOCK_SET_IGNORED_SNTP_RECENT);
    CHECK(clock_decide_app_set(&sntp_edge_below, good) == CLOCK_SET_IGNORED_SNTP_RECENT);
    CHECK(clock_decide_app_set(&sntp_edge, good) == CLOCK_SET_APPLY);           /* 24 h or more: applied */
    CHECK(clock_decide_app_set(&sntp_old, good) == CLOCK_SET_APPLY);
    CHECK(clock_decide_app_set(&app0, good) == CLOCK_SET_APPLY);                /* the app replaces its own time */
    CHECK(clock_decide_app_set(&app_old, good) == CLOCK_SET_APPLY);

    /* an invalid request is refused whatever the source, before the guard */
    const double bad[] = { 0, -1, (double)CLOCK_EPOCH_MIN - 1, (double)CLOCK_EPOCH_MAX, 1797768201532.0, NAN, INFINITY, -INFINITY, 1e300 };
    const clock_view_t *views[] = { &none, &sntp_unknown, &sntp0, &sntp_5min, &sntp_edge, &sntp_old, &app0, &app_old };
    for (size_t b = 0; b < sizeof(bad) / sizeof(bad[0]); b++)
        for (size_t v = 0; v < sizeof(views) / sizeof(views[0]); v++)
            CHECK(clock_decide_app_set(views[v], bad[b]) == CLOCK_SET_OUT_OF_RANGE);

    /* the edges of the range with an SNTP guard: still decided by the range first */
    CHECK(clock_decide_app_set(&sntp0, (double)CLOCK_EPOCH_MIN) == CLOCK_SET_IGNORED_SNTP_RECENT);
    CHECK(clock_decide_app_set(&none, (double)CLOCK_EPOCH_MIN) == CLOCK_SET_APPLY);
    CHECK(clock_decide_app_set(&none, (double)CLOCK_EPOCH_MAX - 0.001) == CLOCK_SET_APPLY);
}

/* The whole story of one board, as the firmware plays it: power cut, the app gives the time, SNTP answers later, the
 * network loses its route, the app gives the time again. */
static void test_story(void)
{
    clock_state_t st;
    memset(&st, 0xA5, sizeof(st));
    int64_t now = 50;                               /* seconds since power-on: no valid clock */
    clock_view_t v = clock_view(now >= CLOCK_VALID_MIN_S, &st, now);
    CHECK(v.source == CLOCK_SOURCE_NONE);

    /* the app gives the time (a request at T0 + 0.5 s) */
    CHECK(clock_decide_app_set(&v, 1797768201.5) == CLOCK_SET_APPLY);
    now = 1797768201;
    clock_state_seal(&st, CLOCK_SOURCE_APP, now);
    v = clock_view(true, &st, now + 3600);
    CHECK(v.source == CLOCK_SOURCE_APP && v.has_age && v.age_s == 3600);

    /* SNTP answers 2 h later: it wins, the age starts again */
    now += 7200;
    clock_state_seal(&st, CLOCK_SOURCE_SNTP, now);
    v = clock_view(true, &st, now + 10);
    CHECK(v.source == CLOCK_SOURCE_SNTP && v.age_s == 10);
    CHECK(clock_decide_app_set(&v, (double)now) == CLOCK_SET_IGNORED_SNTP_RECENT);

    /* the route is lost: 23 h 59 min 50 s later the guard still holds, 10 s later it does not */
    v = clock_view(true, &st, now + 86399);
    CHECK(clock_decide_app_set(&v, (double)now) == CLOCK_SET_IGNORED_SNTP_RECENT);
    v = clock_view(true, &st, now + 86400);
    CHECK(clock_decide_app_set(&v, (double)now) == CLOCK_SET_APPLY);

    /* the app gives the time: the source is the app */
    clock_state_seal(&st, CLOCK_SOURCE_APP, now + 86400);
    v = clock_view(true, &st, now + 86401);
    CHECK(v.source == CLOCK_SOURCE_APP && v.age_s == 1);

    /* a power cut: the clock and the state are lost together */
    memset(&st, 0, sizeof(st));
    v = clock_view(false, &st, 30);
    CHECK(v.source == CLOCK_SOURCE_NONE);
}

static void test_names(void)
{
    CHECK(strcmp(clock_source_name(CLOCK_SOURCE_NONE), "none") == 0);
    CHECK(strcmp(clock_source_name(CLOCK_SOURCE_SNTP), "sntp") == 0);
    CHECK(strcmp(clock_source_name(CLOCK_SOURCE_APP), "app") == 0);
    CHECK(strcmp(clock_source_name((clock_source_t)99), "none") == 0);
}

int main(void)
{
    test_layout();
    test_state();
    test_view();
    test_range();
    test_decision();
    test_story();
    test_names();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
