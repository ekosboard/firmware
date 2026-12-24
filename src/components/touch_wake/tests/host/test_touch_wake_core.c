/* Host test of touch_wake_core.c: the text of a range, the rules, the stored form, "is a range open", "when does it change"
 * (checked against a minute-by-minute walk, in zones with and without a change of time), and the decision. No ESP-IDF.
 * Timezones are POSIX strings so that the test needs no tzdata. */
#define _GNU_SOURCE
#include "touch_wake.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("  FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define TZ_PARIS    "CET-1CEST,M3.5.0,M10.5.0/3"
#define TZ_SYDNEY   "AEST-10AEDT,M10.1.0,M4.1.0/3"
#define TZ_KOLKATA  "IST-5:30"
#define TZ_NEPAL    "NPT-5:45"
#define TZ_LORDHOWE "LHST-10:30LHDT-11,M10.1.0,M4.1.0"      /* a 30 minute change of time */
#define TZ_SANTIAGO "<-04>4<-03>,M9.1.6/24,M4.1.6/24"
#define TZ_UTC      "UTC0"

static void set_tz(const char *tz)
{
    setenv("TZ", tz, 1);
    tzset();
}

/* local wall-clock time -> epoch, in the current zone (never used for a time that does not exist or happens twice) */
static time_t local(int y, int mo, int d, int h, int mi, int s)
{
    struct tm tm = { .tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_hour = h, .tm_min = mi, .tm_sec = s, .tm_isdst = -1 };
    return mktime(&tm);
}

static touch_wake_cfg_t cfg1(uint16_t start, uint16_t end, uint8_t days)
{
    touch_wake_cfg_t c;
    touch_wake_cfg_default(&c);
    c.enabled = true;
    c.count = 1;
    c.ranges[0] = (touch_wake_range_t){ start, end, days };
    return c;
}
#define HM(h, m) ((uint16_t)((h) * 60 + (m)))
#define MON (1 << 0)
#define TUE (1 << 1)
#define WED (1 << 2)
#define THU (1 << 3)
#define FRI (1 << 4)
#define SAT (1 << 5)
#define SUN (1 << 6)

/* ---------------------------------------------------------------------------------------------------------------- text */

static void test_text(void)
{
    uint16_t m = 9999;
    static const struct { const char *s; int ok; int v; } starts[] = {
        { "00:00", 1, 0 }, { "00:01", 1, 1 }, { "06:00", 1, 360 }, { "08:30", 1, 510 }, { "12:59", 1, 779 }, { "23:59", 1, 1439 },
        { "24:00", 0, 0 }, { "24:01", 0, 0 }, { "23:60", 0, 0 }, { "25:00", 0, 0 }, { "99:99", 0, 0 },
        { "6:00", 0, 0 }, { "06:0", 0, 0 }, { "06:000", 0, 0 }, { "006:00", 0, 0 }, { "06.00", 0, 0 }, { "06-00", 0, 0 },
        { "0600", 0, 0 }, { "", 0, 0 }, { ":", 0, 0 }, { "06:00 ", 0, 0 }, { " 06:00", 0, 0 }, { "+6:00", 0, 0 }, { "-1:00", 0, 0 },
        { "0a:00", 0, 0 }, { "06:0a", 0, 0 }, { "０6:00", 0, 0 }, { "06:00\n", 0, 0 }, { "06:00:00", 0, 0 }, { "6h00", 0, 0 },
    };
    for (size_t i = 0; i < sizeof(starts) / sizeof(starts[0]); i++)
    {
        m = 9999;
        int ok = touch_wake_parse_start(starts[i].s, &m);
        CHECK(ok == starts[i].ok, "start '%s' ok=%d", starts[i].s, ok);
        CHECK(ok ? (m == starts[i].v) : (m == 9999), "start '%s' value %u", starts[i].s, m);
    }
    CHECK(!touch_wake_parse_start(NULL, &m), "start NULL");
    CHECK(touch_wake_parse_start("06:00", NULL), "start with no out");

    static const struct { const char *s; int ok; int v; } ends[] = {
        { "00:00", 0, 0 }, { "00:01", 1, 1 }, { "08:00", 1, 480 }, { "23:59", 1, 1439 }, { "24:00", 1, 1440 },
        { "24:01", 0, 0 }, { "25:00", 0, 0 }, { "23:60", 0, 0 }, { "8:00", 0, 0 }, { "", 0, 0 }, { "24:0", 0, 0 }, { "24:00 ", 0, 0 },
    };
    for (size_t i = 0; i < sizeof(ends) / sizeof(ends[0]); i++)
    {
        m = 9999;
        int ok = touch_wake_parse_end(ends[i].s, &m);
        CHECK(ok == ends[i].ok, "end '%s' ok=%d", ends[i].s, ok);
        CHECK(ok ? (m == ends[i].v) : (m == 9999), "end '%s' value %u", ends[i].s, m);
    }
    CHECK(!touch_wake_parse_end(NULL, &m), "end NULL");

    char buf[6];
    touch_wake_format_minutes(0, buf);      CHECK(strcmp(buf, "00:00") == 0, "format 0 '%s'", buf);
    touch_wake_format_minutes(1, buf);      CHECK(strcmp(buf, "00:01") == 0, "format 1 '%s'", buf);
    touch_wake_format_minutes(510, buf);    CHECK(strcmp(buf, "08:30") == 0, "format 510 '%s'", buf);
    touch_wake_format_minutes(1439, buf);   CHECK(strcmp(buf, "23:59") == 0, "format 1439 '%s'", buf);
    touch_wake_format_minutes(1440, buf);   CHECK(strcmp(buf, "24:00") == 0, "format 1440 '%s'", buf);
    touch_wake_format_minutes(5000, buf);   CHECK(strcmp(buf, "24:00") == 0, "format over '%s'", buf);
    /* every minute of the day goes there and back */
    for (uint16_t v = 0; v <= 1440; v++)
    {
        touch_wake_format_minutes(v, buf);
        uint16_t back = 9999;
        int ok = (v == 0) ? touch_wake_parse_start(buf, &back) : touch_wake_parse_end(buf, &back);
        if (v < 1440 && v > 0)
            ok = ok && touch_wake_parse_start(buf, &back);
        CHECK(ok && back == v, "round trip %u '%s' -> %u", v, buf, back);
    }

    static const char *const names[] = { "mon", "tue", "wed", "thu", "fri", "sat", "sun" };
    for (uint8_t i = 0; i < 7; i++)
    {
        uint8_t d = 99;
        CHECK(touch_wake_day_parse(names[i], &d) && d == i, "day %s", names[i]);
        CHECK(strcmp(touch_wake_day_name(i), names[i]) == 0, "name %u", i);
    }
    static const char *const bad_days[] = { "Mon", "MON", "monday", "mo", "mon ", " mon", "", "1", "sunday", "thur", "tues", "sat\n" };
    for (size_t i = 0; i < sizeof(bad_days) / sizeof(bad_days[0]); i++)
    {
        uint8_t d = 99;
        CHECK(!touch_wake_day_parse(bad_days[i], &d) && d == 99, "bad day '%s'", bad_days[i]);
    }
    CHECK(!touch_wake_day_parse(NULL, NULL), "day NULL");
    CHECK(strcmp(touch_wake_day_name(7), "") == 0 && strcmp(touch_wake_day_name(255), "") == 0, "name out of range");
}

/* ---------------------------------------------------------------------------------------------------------------- rules */

static void test_rules(void)
{
    touch_wake_range_t r = { 360, 480, 0 };
    CHECK(touch_wake_range_valid(&r), "plain");
    r = (touch_wake_range_t){ 0, 1440, 0 };            CHECK(touch_wake_range_valid(&r), "whole day");
    r = (touch_wake_range_t){ 1320, 120, 0 };          CHECK(touch_wake_range_valid(&r), "passes midnight");
    r = (touch_wake_range_t){ 1439, 1440, 0 };         CHECK(touch_wake_range_valid(&r), "last minute");
    r = (touch_wake_range_t){ 0, 1, 0x7F };            CHECK(touch_wake_range_valid(&r), "first minute, every day listed");
    r = (touch_wake_range_t){ 360, 360, 0 };           CHECK(!touch_wake_range_valid(&r), "start == end");
    r = (touch_wake_range_t){ 0, 0, 0 };               CHECK(!touch_wake_range_valid(&r), "end 0");
    r = (touch_wake_range_t){ 1440, 60, 0 };           CHECK(!touch_wake_range_valid(&r), "start 1440");
    r = (touch_wake_range_t){ 60, 1441, 0 };           CHECK(!touch_wake_range_valid(&r), "end 1441");
    r = (touch_wake_range_t){ 1440, 1440, 0 };         CHECK(!touch_wake_range_valid(&r), "both 1440");
    r = (touch_wake_range_t){ 60, 120, 0x80 };         CHECK(!touch_wake_range_valid(&r), "a bit above sunday");
    r = (touch_wake_range_t){ 60, 120, 0xFF };         CHECK(!touch_wake_range_valid(&r), "every bit");
    CHECK(!touch_wake_range_valid(NULL), "NULL");

    touch_wake_cfg_t c;
    touch_wake_cfg_default(&c);
    CHECK(touch_wake_cfg_valid(&c) && !c.enabled && c.count == 0, "default is off and valid");
    c.enabled = true;
    CHECK(!touch_wake_cfg_valid(&c), "on with no range");
    c = cfg1(360, 480, 0);
    CHECK(touch_wake_cfg_valid(&c), "one range");
    {   /* 9 ranges: the ninth is a good range just after the structure, so that only the count can refuse it */
        struct { touch_wake_cfg_t cfg; touch_wake_range_t ninth; } big;
        touch_wake_cfg_default(&big.cfg);
        big.cfg.enabled = true;
        big.cfg.count = 8;
        for (int i = 0; i < 8; i++)
            big.cfg.ranges[i] = (touch_wake_range_t){ (uint16_t)(i * 60), (uint16_t)(i * 60 + 30), 0 };
        CHECK(touch_wake_cfg_valid(&big.cfg), "the same with 8 ranges is valid");
        big.cfg.count = 9;
        big.ninth = (touch_wake_range_t){ 60, 120, 0 };
        CHECK(!touch_wake_cfg_valid(&big.cfg), "9 ranges");
    }
    c.count = 8;
    for (int i = 0; i < 8; i++)
        c.ranges[i] = (touch_wake_range_t){ (uint16_t)(i * 60), (uint16_t)(i * 60 + 30), 0 };
    CHECK(touch_wake_cfg_valid(&c), "8 ranges");
    c.ranges[7].end = c.ranges[7].start;
    CHECK(!touch_wake_cfg_valid(&c), "the 8th is not valid");
    c.ranges[7].end = c.ranges[7].start + 30;
    c.enabled = false;
    CHECK(touch_wake_cfg_valid(&c), "off with ranges is fine");
    CHECK(!touch_wake_cfg_valid(NULL), "NULL");
}

/* ---------------------------------------------------------------------------------------------------------------- stored form */

static uint32_t rng_state = 12345;
static uint32_t rnd(void)
{
    rng_state = rng_state * 1664525u + 1013904223u;
    return rng_state >> 8;
}

static void random_cfg(touch_wake_cfg_t *c)
{
    touch_wake_cfg_default(c);
    c->count = (uint8_t)(rnd() % (TOUCH_WAKE_MAX_RANGES + 1));
    for (uint8_t i = 0; i < c->count; i++)
    {
        uint16_t s = (uint16_t)(rnd() % 1440);
        uint16_t e;
        do { e = (uint16_t)(1 + rnd() % 1440); } while (e == s);
        /* round to 5 minutes most of the time, any minute otherwise */
        if (rnd() % 4)
        {
            s = (uint16_t)(s / 5 * 5);
            if (e != 1440)
            {
                e = (uint16_t)(e / 5 * 5);
                if (e == 0)
                    e = 5;
            }
        }
        c->ranges[i] = (touch_wake_range_t){ s, e, (uint8_t)((rnd() % 3 == 0) ? 0 : (1 + rnd() % 127)) };
        if (c->ranges[i].start == c->ranges[i].end)
            c->ranges[i].end = (uint16_t)(c->ranges[i].start == 1439 ? 1440 : c->ranges[i].start + 1);
    }
    c->enabled = c->count > 0 && (rnd() & 1);
}

static bool cfg_equal(const touch_wake_cfg_t *a, const touch_wake_cfg_t *b)
{
    if (a->enabled != b->enabled || a->count != b->count)
        return false;
    for (uint8_t i = 0; i < a->count; i++)
        if (a->ranges[i].start != b->ranges[i].start || a->ranges[i].end != b->ranges[i].end || a->ranges[i].days != b->ranges[i].days)
            return false;
    return true;
}

static void test_blob(void)
{
    uint8_t blob[TOUCH_WAKE_BLOB_MAX + 8];
    touch_wake_cfg_t c, back;

    touch_wake_cfg_default(&c);
    size_t n = touch_wake_blob_encode(&c, blob, sizeof(blob));
    CHECK(n == 3 && blob[0] == 1 && blob[1] == 0 && blob[2] == 0, "default encodes to 3 bytes (%zu)", n);
    CHECK(touch_wake_blob_decode(blob, n, &back) && cfg_equal(&c, &back), "default round trip");

    c = cfg1(360, 480, MON | FRI);
    n = touch_wake_blob_encode(&c, blob, sizeof(blob));
    CHECK(n == 8, "one range is 8 bytes (%zu)", n);
    static const uint8_t expect[8] = { 1, 1, 1, 0x68, 0x01, 0xE0, 0x01, 0x11 };
    CHECK(memcmp(blob, expect, 8) == 0, "the layout is pinned: a blob written by this version must stay readable");
    CHECK(touch_wake_blob_encode(&c, blob, 7) == 0 && touch_wake_blob_encode(&c, blob, 0) == 0, "cap too small");
    CHECK(touch_wake_blob_encode(&c, NULL, 100) == 0, "no buffer");
    touch_wake_cfg_t bad = c;
    bad.ranges[0].end = bad.ranges[0].start;
    CHECK(touch_wake_blob_encode(&bad, blob, sizeof(blob)) == 0, "an invalid configuration is not encoded");
    touch_wake_cfg_default(&bad);
    bad.enabled = true;
    CHECK(touch_wake_blob_encode(&bad, blob, sizeof(blob)) == 0, "on with no range is not encoded");

    /* 8 ranges are 43 bytes */
    touch_wake_cfg_default(&c);
    c.enabled = true;
    c.count = 8;
    for (int i = 0; i < 8; i++)
        c.ranges[i] = (touch_wake_range_t){ (uint16_t)(i * 100), (uint16_t)(i * 100 + 50), (uint8_t)(i + 1) };
    n = touch_wake_blob_encode(&c, blob, sizeof(blob));
    CHECK(n == TOUCH_WAKE_BLOB_MAX && n == 43, "8 ranges: %zu", n);
    CHECK(touch_wake_blob_decode(blob, n, &back) && cfg_equal(&c, &back), "8 ranges round trip");

    /* random round trips, truncation at every length, every byte changed to every value */
    for (int k = 0; k < 400; k++)
    {
        random_cfg(&c);
        n = touch_wake_blob_encode(&c, blob, sizeof(blob));
        CHECK(n == 3 + 5u * c.count, "random %d length %zu", k, n);
        CHECK(touch_wake_blob_decode(blob, n, &back) && cfg_equal(&c, &back), "random %d round trip", k);
        for (size_t l = 0; l < n; l++)
        {
            touch_wake_cfg_t junk = c;
            CHECK(!touch_wake_blob_decode(blob, l, &junk), "random %d cut at %zu is refused", k, l);
            CHECK(junk.count == 0 && !junk.enabled, "random %d cut at %zu leaves the default", k, l);
        }
        CHECK(!touch_wake_blob_decode(blob, n + 1, &back), "random %d one byte too long", k);
    }
    for (int k = 0; k < 60; k++)
    {
        random_cfg(&c);
        n = touch_wake_blob_encode(&c, blob, sizeof(blob));
        for (size_t i = 0; i < n; i++)
            for (int v = 0; v < 256; v++)
            {
                uint8_t mut[TOUCH_WAKE_BLOB_MAX];
                memcpy(mut, blob, n);
                mut[i] = (uint8_t)v;
                touch_wake_cfg_t out;
                bool ok = touch_wake_blob_decode(mut, n, &out);
                /* whatever the answer, what comes out is a valid configuration */
                CHECK(touch_wake_cfg_valid(&out), "mutation of byte %zu to %d gave an invalid configuration", i, v);
                if (!ok)
                    CHECK(out.count == 0 && !out.enabled, "a refused blob leaves the default");
            }
    }
    CHECK(!touch_wake_blob_decode(NULL, 5, &back) && back.count == 0, "NULL blob");
    uint8_t v2[3] = { 2, 0, 0 };
    CHECK(!touch_wake_blob_decode(v2, 3, &back), "a blob of another version");
    uint8_t v0[3] = { 0, 0, 0 };
    CHECK(!touch_wake_blob_decode(v0, 3, &back), "version 0");
    uint8_t en2[3] = { 1, 2, 0 };
    CHECK(!touch_wake_blob_decode(en2, 3, &back), "enabled = 2");
    uint8_t on_empty[3] = { 1, 1, 0 };
    CHECK(!touch_wake_blob_decode(on_empty, 3, &back), "on with no range");
    uint8_t n9[3 + 45] = { 1, 0, 9 };
    CHECK(!touch_wake_blob_decode(n9, sizeof(n9), &back), "9 ranges");
    CHECK(touch_wake_blob_decode(v2 + 0, 0, NULL) == false, "len 0, no out");
    uint8_t ok3[3] = { 1, 0, 0 };
    CHECK(touch_wake_blob_decode(ok3, 3, NULL), "no out is allowed");
}

/* ---------------------------------------------------------------------------------------------------------------- open */

static void test_open_paris(void)
{
    set_tz(TZ_PARIS);
    /* 2026-12-21 is a monday */
    touch_wake_cfg_t c = cfg1(HM(6, 0), HM(8, 0), 0);
    CHECK(!touch_wake_ranges_open(&c, local(2026, 12, 21, 5, 59, 59)), "before");
    CHECK(touch_wake_ranges_open(&c, local(2026, 12, 21, 6, 0, 0)), "start included");
    CHECK(touch_wake_ranges_open(&c, local(2026, 12, 21, 7, 59, 59)), "last second");
    CHECK(!touch_wake_ranges_open(&c, local(2026, 12, 21, 8, 0, 0)), "end excluded");
    CHECK(touch_wake_ranges_open(&c, local(2026, 12, 27, 7, 0, 0)), "sunday, every day");
    c.enabled = false;
    CHECK(touch_wake_ranges_open(&c, local(2026, 12, 21, 7, 0, 0)), "enabled is not looked at here");

    c = cfg1(HM(19, 0), HM(20, 30), MON | TUE | WED | THU | FRI);
    CHECK(touch_wake_ranges_open(&c, local(2026, 12, 21, 19, 0, 0)), "monday evening");
    CHECK(touch_wake_ranges_open(&c, local(2026, 12, 25, 20, 29, 0)), "friday evening");
    CHECK(!touch_wake_ranges_open(&c, local(2026, 12, 26, 19, 30, 0)), "saturday: not listed");
    CHECK(!touch_wake_ranges_open(&c, local(2026, 12, 27, 19, 30, 0)), "sunday: not listed");

    /* passes midnight, on monday only */
    c = cfg1(HM(22, 0), HM(2, 0), MON);
    CHECK(!touch_wake_ranges_open(&c, local(2026, 12, 21, 21, 59, 0)), "monday 21:59");
    CHECK(touch_wake_ranges_open(&c, local(2026, 12, 21, 22, 0, 0)), "monday 22:00");
    CHECK(touch_wake_ranges_open(&c, local(2026, 12, 21, 23, 59, 59)), "monday 23:59:59");
    CHECK(touch_wake_ranges_open(&c, local(2026, 12, 22, 0, 0, 0)), "tuesday 00:00: the range of monday");
    CHECK(touch_wake_ranges_open(&c, local(2026, 12, 22, 1, 59, 59)), "tuesday 01:59:59");
    CHECK(!touch_wake_ranges_open(&c, local(2026, 12, 22, 2, 0, 0)), "tuesday 02:00");
    CHECK(!touch_wake_ranges_open(&c, local(2026, 12, 22, 22, 30, 0)), "tuesday evening: not listed");
    CHECK(!touch_wake_ranges_open(&c, local(2026, 12, 21, 1, 0, 0)), "monday 01:00: the morning after sunday, not listed");
    CHECK(!touch_wake_ranges_open(&c, local(2026, 12, 27, 23, 0, 0)), "sunday 23:00");
    CHECK(touch_wake_ranges_open(&c, local(2026, 12, 28, 23, 0, 0)), "the next monday");

    /* friday and saturday evenings until 02:00 */
    c = cfg1(HM(22, 0), HM(2, 0), FRI | SAT);
    CHECK(touch_wake_ranges_open(&c, local(2026, 12, 26, 1, 0, 0)), "saturday 01:00 (friday's range)");
    CHECK(touch_wake_ranges_open(&c, local(2026, 12, 27, 1, 0, 0)), "sunday 01:00 (saturday's range)");
    CHECK(!touch_wake_ranges_open(&c, local(2026, 12, 28, 1, 0, 0)), "monday 01:00 (sunday not listed)");
    CHECK(!touch_wake_ranges_open(&c, local(2026, 12, 25, 1, 0, 0)), "friday 01:00 (thursday not listed)");

    /* sunday evening into monday: the week wraps */
    c = cfg1(HM(23, 0), HM(1, 0), SUN);
    CHECK(touch_wake_ranges_open(&c, local(2026, 12, 21, 0, 30, 0)), "monday 00:30 is sunday's range");
    CHECK(touch_wake_ranges_open(&c, local(2026, 12, 27, 23, 30, 0)), "sunday 23:30");

    /* the whole day */
    c = cfg1(0, 1440, 0);
    for (int h = 0; h < 24; h++)
        CHECK(touch_wake_ranges_open(&c, local(2026, 12, 23, h, 0, 0)) && touch_wake_ranges_open(&c, local(2026, 12, 23, h, 59, 59)), "whole day %d", h);
    /* until midnight, then not the day after */
    c = cfg1(HM(20, 0), 1440, MON);
    CHECK(touch_wake_ranges_open(&c, local(2026, 12, 21, 23, 59, 59)), "monday 23:59:59");
    CHECK(!touch_wake_ranges_open(&c, local(2026, 12, 22, 0, 0, 0)), "tuesday 00:00: 24:00 is the end");
    /* a range from midnight */
    c = cfg1(0, HM(1, 0), TUE);
    CHECK(touch_wake_ranges_open(&c, local(2026, 12, 22, 0, 0, 0)) && !touch_wake_ranges_open(&c, local(2026, 12, 21, 23, 59, 59)), "tuesday 00:00");

    /* the union of overlapping ranges, and no range */
    c.count = 2;
    c.ranges[0] = (touch_wake_range_t){ HM(6, 0), HM(8, 0), 0 };
    c.ranges[1] = (touch_wake_range_t){ HM(7, 0), HM(9, 0), 0 };
    CHECK(touch_wake_ranges_open(&c, local(2026, 12, 23, 6, 30, 0)) && touch_wake_ranges_open(&c, local(2026, 12, 23, 7, 30, 0)) &&
          touch_wake_ranges_open(&c, local(2026, 12, 23, 8, 30, 0)) && !touch_wake_ranges_open(&c, local(2026, 12, 23, 9, 0, 0)), "union");
    touch_wake_cfg_default(&c);
    CHECK(!touch_wake_ranges_open(&c, local(2026, 12, 23, 7, 0, 0)), "no range");
    CHECK(!touch_wake_ranges_open(NULL, 0), "NULL");
    /* a range that means nothing is never open and never gives a change (it cannot be stored or posted) */
    {
        time_t w;
        touch_wake_cfg_t bad = cfg1(HM(6, 0), HM(6, 0), 0);
        CHECK(!touch_wake_ranges_open(&bad, local(2026, 12, 23, 6, 0, 0)) && !touch_wake_ranges_open(&bad, local(2026, 12, 23, 12, 0, 0)), "start == end is never open");
        CHECK(!touch_wake_next_change(&bad, local(2026, 12, 23, 5, 0, 0), &w), "start == end gives no change");
        bad = cfg1(HM(6, 0), 0, 0);
        CHECK(!touch_wake_ranges_open(&bad, local(2026, 12, 23, 7, 0, 0)) && !touch_wake_next_change(&bad, local(2026, 12, 23, 5, 0, 0), &w), "end 0 is never open");
        bad = cfg1(HM(6, 0), HM(8, 0), 0x80);
        CHECK(!touch_wake_ranges_open(&bad, local(2026, 12, 23, 7, 0, 0)), "a day bit above sunday is not a range");
    }

    /* an explicit list of the seven days is the same as none */
    touch_wake_cfg_t all = cfg1(HM(6, 0), HM(8, 0), TOUCH_WAKE_DAYS_ALL), none = cfg1(HM(6, 0), HM(8, 0), 0);
    for (int d = 21; d <= 27; d++)
        CHECK(touch_wake_ranges_open(&all, local(2026, 12, d, 7, 0, 0)) == touch_wake_ranges_open(&none, local(2026, 12, d, 7, 0, 0)), "all days == no list");
}

/* The range 02:00 .. 03:00 on the night the clock changes (Paris, 2027-03-28 and 2027-10-31): the wall clock decides. */
static void test_open_dst(void)
{
    set_tz(TZ_PARIS);
    touch_wake_cfg_t c = cfg1(HM(2, 0), HM(4, 0), 0);
    time_t before_gap = local(2027, 3, 28, 1, 59, 0);            /* CET */
    CHECK(!touch_wake_ranges_open(&c, before_gap), "01:59 CET");
    CHECK(touch_wake_ranges_open(&c, before_gap + 60), "the wall clock jumped to 03:00: inside 02:00-04:00");
    CHECK(touch_wake_ranges_open(&c, before_gap + 60 + 3599), "03:59:59 CEST");
    CHECK(!touch_wake_ranges_open(&c, before_gap + 60 + 3600), "04:00 CEST");
    /* the day has 23 hours: a whole-day range is open all of it */
    c = cfg1(0, 1440, 0);
    for (time_t t = local(2027, 3, 28, 0, 0, 0); t < local(2027, 3, 29, 0, 0, 0); t += 600)
        if (!touch_wake_ranges_open(&c, t)) { CHECK(0, "whole day, short day, at %ld", (long)t); break; }
    /* autumn: 02:30 happens twice; the range 02:15-02:45 is open twice for 30 minutes */
    c = cfg1(HM(2, 15), HM(2, 45), 0);
    int open_minutes = 0;
    for (time_t t = local(2027, 10, 30, 23, 0, 0); t < local(2027, 11, 1, 0, 0, 0); t += 60)
        if (touch_wake_ranges_open(&c, t)) open_minutes++;
    CHECK(open_minutes == 2 * 30, "the repeated hour opens the range twice: %d minutes", open_minutes);
}

/* ---------------------------------------------------------------------------------------------------------------- next change */

/* the reference: walk minute by minute, up to 9 days; 0 when nothing changes */
static time_t walk_next(const touch_wake_cfg_t *c, time_t now)
{
    bool s = touch_wake_ranges_open(c, now);
    time_t t = now - (now % 60) + 60;
    for (int i = 0; i < 9 * 1440 + 5; i++, t += 60)
        if (touch_wake_ranges_open(c, t) != s)
            return t;
    return 0;
}

static void test_next_basic(void)
{
    set_tz(TZ_PARIS);
    time_t w;
    touch_wake_cfg_t c = cfg1(HM(6, 0), HM(8, 0), 0);
    CHECK(touch_wake_next_change(&c, local(2026, 12, 23, 5, 0, 0), &w) && w == local(2026, 12, 23, 6, 0, 0), "before the start");
    CHECK(touch_wake_next_change(&c, local(2026, 12, 23, 6, 0, 0), &w) && w == local(2026, 12, 23, 8, 0, 0), "at the start: the end is next");
    CHECK(touch_wake_next_change(&c, local(2026, 12, 23, 7, 59, 59), &w) && w == local(2026, 12, 23, 8, 0, 0), "one second before the end");
    CHECK(touch_wake_next_change(&c, local(2026, 12, 23, 8, 0, 0), &w) && w == local(2026, 12, 24, 6, 0, 0), "at the end: tomorrow's start");
    CHECK(touch_wake_next_change(&c, local(2026, 12, 23, 23, 59, 59), &w) && w == local(2026, 12, 24, 6, 0, 0), "late evening");

    /* weekdays only: friday evening to monday morning */
    c = cfg1(HM(6, 0), HM(8, 0), MON | TUE | WED | THU | FRI);
    CHECK(touch_wake_next_change(&c, local(2026, 12, 25, 8, 0, 0), &w) && w == local(2026, 12, 28, 6, 0, 0), "friday end -> monday start");
    CHECK(touch_wake_next_change(&c, local(2026, 12, 26, 12, 0, 0), &w) && w == local(2026, 12, 28, 6, 0, 0), "saturday noon");
    /* a single day of the week: a week away */
    c = cfg1(HM(6, 0), HM(8, 0), MON);
    CHECK(touch_wake_next_change(&c, local(2026, 12, 21, 8, 0, 0), &w) && w == local(2026, 12, 28, 6, 0, 0), "monday end -> next monday (7 days)");
    CHECK(touch_wake_next_change(&c, local(2026, 12, 21, 6, 0, 0), &w) && w == local(2026, 12, 21, 8, 0, 0), "monday start");

    /* passes midnight */
    c = cfg1(HM(22, 0), HM(2, 0), MON);
    CHECK(touch_wake_next_change(&c, local(2026, 12, 21, 21, 0, 0), &w) && w == local(2026, 12, 21, 22, 0, 0), "to the start");
    CHECK(touch_wake_next_change(&c, local(2026, 12, 21, 23, 0, 0), &w) && w == local(2026, 12, 22, 2, 0, 0), "to the end, tomorrow");
    CHECK(touch_wake_next_change(&c, local(2026, 12, 22, 1, 0, 0), &w) && w == local(2026, 12, 22, 2, 0, 0), "in the morning after");

    /* overlapping ranges: the boundary inside the union is skipped */
    c.count = 2;
    c.ranges[0] = (touch_wake_range_t){ HM(6, 0), HM(8, 0), 0 };
    c.ranges[1] = (touch_wake_range_t){ HM(7, 0), HM(9, 0), 0 };
    CHECK(touch_wake_next_change(&c, local(2026, 12, 23, 6, 30, 0), &w) && w == local(2026, 12, 23, 9, 0, 0), "07:00 and 08:00 do not change the union");
    /* adjacent ranges: 06:00-08:00 and 08:00-09:00 are one */
    c.ranges[1] = (touch_wake_range_t){ HM(8, 0), HM(9, 0), 0 };
    CHECK(touch_wake_next_change(&c, local(2026, 12, 23, 6, 30, 0), &w) && w == local(2026, 12, 23, 9, 0, 0), "adjacent ranges");
    /* two ranges whose boundaries touch the same minute */
    c.ranges[0] = (touch_wake_range_t){ HM(6, 0), HM(8, 0), 0 };
    c.ranges[1] = (touch_wake_range_t){ HM(6, 0), HM(8, 0), 0 };
    CHECK(touch_wake_next_change(&c, local(2026, 12, 23, 5, 0, 0), &w) && w == local(2026, 12, 23, 6, 0, 0), "the same range twice");

    /* never changes */
    c = cfg1(0, 1440, 0);
    CHECK(!touch_wake_next_change(&c, local(2026, 12, 23, 12, 0, 0), &w), "the whole day, every day: never");
    c.count = 2;
    c.ranges[0] = (touch_wake_range_t){ 0, HM(12, 0), 0 };
    c.ranges[1] = (touch_wake_range_t){ HM(12, 0), 1440, 0 };
    CHECK(!touch_wake_next_change(&c, local(2026, 12, 23, 12, 0, 0), &w), "two ranges that make the whole day: never");
    c = cfg1(HM(22, 0), HM(21, 59), 0);                     /* 22:00 -> 21:59: 23 h 59 min a day, a change every day */
    CHECK(touch_wake_next_change(&c, local(2026, 12, 23, 12, 0, 0), &w) && w == local(2026, 12, 23, 21, 59, 0), "a gap of one minute");
    touch_wake_cfg_default(&c);
    CHECK(!touch_wake_next_change(&c, local(2026, 12, 23, 12, 0, 0), &w), "no range");
    CHECK(!touch_wake_next_change(NULL, 0, &w), "NULL");
    c = cfg1(HM(6, 0), HM(8, 0), 0);
    CHECK(touch_wake_next_change(&c, local(2026, 12, 23, 5, 0, 0), NULL), "no out is allowed");
}

static void check_against_walk(const touch_wake_cfg_t *c, time_t now, int exact, const char *what)
{
    time_t w = 0, ref = walk_next(c, now);
    bool found = touch_wake_next_change(c, now, &w);
    if (ref == 0)
    {
        CHECK(!found, "%s: the walk finds no change in 9 days, the function says %ld (now %ld)", what, (long)w, (long)now);
        return;
    }
    CHECK(found, "%s: the walk finds %ld, the function nothing (now %ld)", what, (long)ref, (long)now);
    if (!found)
        return;
    CHECK(w > now, "%s: not after now", what);
    CHECK(touch_wake_ranges_open(c, w) != touch_wake_ranges_open(c, now), "%s: the state at %ld is the state now", what, (long)w);
    CHECK(w >= ref, "%s: %ld is before the first change %ld", what, (long)w, (long)ref);
    if (exact)
        CHECK(w == ref, "%s: %ld is not the first change %ld (now %ld)", what, (long)w, (long)ref, (long)now);
    else
        CHECK(w <= ref + 3600, "%s: %ld is more than an hour after the first change %ld", what, (long)w, (long)ref);
}

/* a time of year far from any change of time: the function is exact */
static void test_next_random(const char *tz, int y, int m, const char *name, int cases)
{
    set_tz(tz);
    for (int k = 0; k < cases; k++)
    {
        touch_wake_cfg_t c;
        random_cfg(&c);
        if (c.count == 0)
            continue;
        time_t now = local(y, m, 1 + (int)(rnd() % 28), (int)(rnd() % 24), (int)(rnd() % 60), (int)(rnd() % 60));
        char what[96];
        snprintf(what, sizeof(what), "%s case %d", name, k);
        check_against_walk(&c, now, 1, what);
    }
}

/* any time of year, including the days of a change: never before the first change, at most an hour after */
static void test_next_random_any_day(const char *tz, const char *name, int cases)
{
    set_tz(tz);
    time_t base = 1798761600;           /* 2027-01-01 */
    for (int k = 0; k < cases; k++)
    {
        touch_wake_cfg_t c;
        random_cfg(&c);
        if (c.count == 0)
            continue;
        time_t now = base + (time_t)(rnd() % (365 * 86400));
        char what[96];
        snprintf(what, sizeof(what), "%s any day %d", name, k);
        check_against_walk(&c, now, 0, what);
    }
}

static void test_next_dst(void)
{
    time_t w;
    set_tz(TZ_PARIS);
    /* spring: 2027-03-28, 02:00 -> 03:00. A range from 01:00 to 04:00 every day. */
    touch_wake_cfg_t c = cfg1(HM(1, 0), HM(4, 0), 0);
    CHECK(touch_wake_next_change(&c, local(2027, 3, 28, 0, 30, 0), &w) && w == local(2027, 3, 28, 1, 0, 0), "spring: the start before the gap");
    CHECK(touch_wake_next_change(&c, local(2027, 3, 28, 1, 30, 0), &w) && w == local(2027, 3, 28, 4, 0, 0), "spring: the end after the gap, in CEST");
    CHECK(w - local(2027, 3, 28, 1, 30, 0) == 90 * 60, "spring: 1 h 30 min of real time between 01:30 and 04:00 (the gap took an hour)");
    /* a range that starts inside the gap (02:30 does not exist): never later than an hour */
    c = cfg1(HM(2, 30), HM(5, 0), 0);
    time_t now = local(2027, 3, 28, 0, 0, 0);
    time_t ref = walk_next(&c, now);
    CHECK(touch_wake_next_change(&c, now, &w) && w >= ref && w <= ref + 3600, "spring, start in the gap: %ld vs %ld", (long)w, (long)ref);
    /* a range that ends inside the gap */
    c = cfg1(HM(0, 30), HM(2, 30), 0);
    now = local(2027, 3, 28, 0, 40, 0);
    ref = walk_next(&c, now);
    CHECK(touch_wake_next_change(&c, now, &w) && w >= ref && w <= ref + 3600, "spring, end in the gap: %ld vs %ld", (long)w, (long)ref);
    /* the night range of the night of the change: 22:00 -> 02:00 on saturday */
    c = cfg1(HM(22, 0), HM(2, 0), SAT);
    now = local(2027, 3, 27, 23, 0, 0);
    ref = walk_next(&c, now);
    CHECK(touch_wake_next_change(&c, now, &w) && w >= ref && w <= ref + 3600, "spring night range ends at 02:00 which does not exist: %ld vs %ld", (long)w, (long)ref);

    /* autumn: 2027-10-31, 03:00 -> 02:00 */
    c = cfg1(HM(1, 0), HM(5, 0), 0);
    CHECK(touch_wake_next_change(&c, local(2027, 10, 31, 0, 30, 0), &w) && w == local(2027, 10, 31, 1, 0, 0), "autumn: the start");
    CHECK(touch_wake_next_change(&c, local(2027, 10, 31, 1, 30, 0), &w) && w == local(2027, 10, 31, 5, 0, 0), "autumn: the end after the repeated hour");
    CHECK(w - local(2027, 10, 31, 1, 30, 0) == 4 * 3600 + 1800, "autumn: 4 h 30 min of real time (the day took an hour more)");
    /* a boundary in the repeated hour */
    c = cfg1(HM(2, 30), HM(4, 0), 0);
    now = local(2027, 10, 31, 0, 0, 0);
    ref = walk_next(&c, now);
    CHECK(touch_wake_next_change(&c, now, &w) && w >= ref && w <= ref + 3600, "autumn, start in the repeated hour: %ld vs %ld", (long)w, (long)ref);
    /* a whole-day range never changes, on a day of 23 or 25 hours either */
    c = cfg1(0, 1440, 0);
    CHECK(!touch_wake_next_change(&c, local(2027, 3, 28, 12, 0, 0), &w) && !touch_wake_next_change(&c, local(2027, 10, 31, 12, 0, 0), &w), "whole day across the changes");

    /* southern hemisphere: the change is in October (2027-10-03, 02:00 -> 03:00) and April */
    set_tz(TZ_SYDNEY);
    c = cfg1(HM(1, 0), HM(4, 0), 0);
    CHECK(touch_wake_next_change(&c, local(2027, 10, 3, 1, 30, 0), &w) && w == local(2027, 10, 3, 4, 0, 0) && w - local(2027, 10, 3, 1, 30, 0) == 90 * 60, "Sydney spring forward");
    CHECK(touch_wake_next_change(&c, local(2027, 4, 4, 1, 30, 0), &w) && w == local(2027, 4, 4, 4, 0, 0), "Sydney autumn");
    /* Lord Howe: a change of 30 minutes */
    set_tz(TZ_LORDHOWE);
    c = cfg1(HM(1, 0), HM(4, 0), 0);
    now = local(2027, 10, 3, 1, 30, 0);
    ref = walk_next(&c, now);
    CHECK(touch_wake_next_change(&c, now, &w) && w >= ref && w <= ref + 3600, "Lord Howe: %ld vs %ld", (long)w, (long)ref);
}

static void test_next_zones(void)
{
    /* exact where nothing changes within the week: Paris in June and January, Sydney in July, Kolkata and Nepal all year */
    test_next_random(TZ_PARIS, 2027, 6, "Paris June", 300);
    test_next_random(TZ_PARIS, 2027, 1, "Paris January", 200);
    test_next_random(TZ_SYDNEY, 2027, 7, "Sydney July", 200);
    test_next_random(TZ_KOLKATA, 2027, 5, "Kolkata", 200);
    test_next_random(TZ_NEPAL, 2027, 9, "Nepal", 200);
    test_next_random(TZ_UTC, 2027, 8, "UTC", 200);
    test_next_random(TZ_SANTIAGO, 2027, 6, "Santiago June", 100);
    /* the whole year, changes included */
    test_next_random_any_day(TZ_PARIS, "Paris", 500);
    test_next_random_any_day(TZ_SYDNEY, "Sydney", 300);
    test_next_random_any_day(TZ_LORDHOWE, "Lord Howe", 200);
    test_next_random_any_day(TZ_KOLKATA, "Kolkata", 100);
}

/* ---------------------------------------------------------------------------------------------------------------- decision */

static void test_decide(void)
{
    set_tz(TZ_PARIS);
    const time_t inside = local(2026, 12, 23, 7, 0, 0), outside = local(2026, 12, 23, 12, 0, 0);
    touch_wake_cfg_t c = cfg1(HM(6, 0), HM(8, 0), 0);
    const touch_wake_env_t good = { .available = true, .touch_ok = true, .battery_ok = true, .time_valid = true };
    touch_wake_decision_t d;

    touch_wake_decide(&c, &good, inside, &d);
    CHECK(d.active && d.reason == TOUCH_WAKE_REASON_NONE, "listening");
    touch_wake_decide(&c, &good, outside, &d);
    CHECK(!d.active && d.reason == TOUCH_WAKE_REASON_OUTSIDE_RANGE, "outside");

    c.enabled = false;
    touch_wake_decide(&c, &good, inside, &d);
    CHECK(!d.active && d.reason == TOUCH_WAKE_REASON_NONE, "off: nothing, no reason");
    c.enabled = true;

    touch_wake_env_t e = good;
    e.available = false;
    touch_wake_decide(&c, &e, inside, &d);
    CHECK(!d.active && d.reason == TOUCH_WAKE_REASON_NONE, "no controller: nothing, no reason");

    e = good; e.time_valid = false;
    touch_wake_decide(&c, &e, inside, &d);
    CHECK(!d.active && d.reason == TOUCH_WAKE_REASON_NO_TIME, "no time");
    e = good; e.touch_ok = false;
    touch_wake_decide(&c, &e, inside, &d);
    CHECK(!d.active && d.reason == TOUCH_WAKE_REASON_TOUCH_ERROR, "touch error");
    e = good; e.battery_ok = false;
    touch_wake_decide(&c, &e, inside, &d);
    CHECK(!d.active && d.reason == TOUCH_WAKE_REASON_BATTERY, "battery, inside a range");
    touch_wake_decide(&c, &e, outside, &d);
    CHECK(!d.active && d.reason == TOUCH_WAKE_REASON_BATTERY, "battery wins over outside_range");

    /* priority: no time > touch error > battery > outside */
    e = (touch_wake_env_t){ .available = true, .touch_ok = false, .battery_ok = false, .time_valid = false };
    touch_wake_decide(&c, &e, outside, &d);
    CHECK(d.reason == TOUCH_WAKE_REASON_NO_TIME, "no time first");
    e.time_valid = true;
    touch_wake_decide(&c, &e, outside, &d);
    CHECK(d.reason == TOUCH_WAKE_REASON_TOUCH_ERROR, "then the touch error");
    e.touch_ok = true;
    touch_wake_decide(&c, &e, outside, &d);
    CHECK(d.reason == TOUCH_WAKE_REASON_BATTERY, "then the battery");
    e.battery_ok = true;
    touch_wake_decide(&c, &e, outside, &d);
    CHECK(d.reason == TOUCH_WAKE_REASON_OUTSIDE_RANGE, "then the hours");

    /* every combination: active only when everything is good and a range is open */
    for (int bits = 0; bits < 16; bits++)
        for (int in = 0; in < 2; in++)
        {
            e = (touch_wake_env_t){ .available = bits & 1, .touch_ok = bits & 2, .battery_ok = bits & 4, .time_valid = bits & 8 };
            touch_wake_decide(&c, &e, in ? inside : outside, &d);
            bool want = (bits == 15) && in;
            CHECK(d.active == want, "combination %d in=%d active=%d", bits, in, d.active);
            CHECK(!d.active || d.reason == TOUCH_WAKE_REASON_NONE, "active has no reason");
            CHECK(d.active || !(bits & 1) || d.reason != TOUCH_WAKE_REASON_NONE, "inactive with a controller has a reason (%d)", bits);
        }

    /* a range that never changes has no next change */
    c = cfg1(0, 1440, 0);
    touch_wake_decide(&c, &good, inside, &d);
    CHECK(d.active && d.reason == TOUCH_WAKE_REASON_NONE, "the whole day: active");

    CHECK(strcmp(touch_wake_reason_str(TOUCH_WAKE_REASON_NONE), "") == 0, "str none");
    CHECK(strcmp(touch_wake_reason_str(TOUCH_WAKE_REASON_OUTSIDE_RANGE), "outside_range") == 0, "str outside");
    CHECK(strcmp(touch_wake_reason_str(TOUCH_WAKE_REASON_NO_TIME), "no_time") == 0, "str no_time");
    CHECK(strcmp(touch_wake_reason_str(TOUCH_WAKE_REASON_BATTERY), "battery") == 0, "str battery");
    CHECK(strcmp(touch_wake_reason_str(TOUCH_WAKE_REASON_TOUCH_ERROR), "touch_error") == 0, "str touch_error");
    CHECK(strcmp(touch_wake_reason_str((touch_wake_reason_t)77), "") == 0, "str unknown");
}

int main(void)
{
    test_text();
    test_rules();
    test_blob();
    test_open_paris();
    test_open_dst();
    test_next_basic();
    test_next_dst();
    test_next_zones();
    test_decide();
    printf("touch_wake_core: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
