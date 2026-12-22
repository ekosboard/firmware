/* Host test of simple_date_model.c (pure C, no LVGL): the class rule at its limits, the numbers of the layouts against the tables of the
 * design SPEC 8.5, the texts of the view (the 7 names of the days, the days 01 to 31, the dashes of a clock that was never set, the edge
 * of the clock test, the time zone), under ASan and UBSan. Exit status 0 = every check passed. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "simple_date_model.h"

static int g_checks, g_failed;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_INT(a, b) do { long x_ = (long)(a), y_ = (long)(b); g_checks++; if (x_ != y_) { g_failed++; \
    printf("FAIL %s:%d: %s is %ld, wanted %ld\n", __FILE__, __LINE__, #a, x_, y_); } } while (0)
#define CHECK_STR(a, b) do { const char *x_ = (a), *y_ = (b); g_checks++; if (strcmp(x_, y_) != 0) { g_failed++; \
    printf("FAIL %s:%d: %s is \"%s\", wanted \"%s\"\n", __FILE__, __LINE__, #a, x_, y_); } } while (0)

static time_t at(int year, int month, int day, int hour, int min)
{
    struct tm tm;
    memset(&tm, 0, sizeof tm);
    tm.tm_year = year - 1900;
    tm.tm_mon = month - 1;
    tm.tm_mday = day;
    tm.tm_hour = hour;
    tm.tm_min = min;
    return timegm(&tm);
}

static void test_class(void)
{
    /* `if (w >= 250 && h >= 200) M; else S;` */
    static const struct { int w, h; simple_date_class_t cls; } c[] = {
        { 170, 170, SIMPLE_DATE_S }, { 249, 200, SIMPLE_DATE_S }, { 250, 199, SIMPLE_DATE_S }, { 250, 200, SIMPLE_DATE_M },
        { 249, 199, SIMPLE_DATE_S }, { 251, 201, SIMPLE_DATE_M }, { 400, 300, SIMPLE_DATE_M }, { 800, 199, SIMPLE_DATE_S },
        { 249, 480, SIMPLE_DATE_S }, { 800, 480, SIMPLE_DATE_M }, { 480, 320, SIMPLE_DATE_M }, { 200, 400, SIMPLE_DATE_S },
        { 0, 0, SIMPLE_DATE_S }, { -1, 500, SIMPLE_DATE_S }, { 500, -1, SIMPLE_DATE_S }, { 65535, 65535, SIMPLE_DATE_M },
    };
    for (size_t i = 0; i < sizeof c / sizeof c[0]; i++)
    {
        CHECK_INT(simple_date_class(c[i].w, c[i].h), c[i].cls);
        simple_date_layout_t l;
        simple_date_layout(c[i].w, c[i].h, false, &l);
        CHECK_INT(l.cls, c[i].cls);
    }
    /* every size around the limits, against the rule written the long way */
    for (int w = 245; w <= 255; w++)
        for (int h = 195; h <= 205; h++)
            CHECK_INT(simple_date_class(w, h), (w >= 250 && h >= 200) ? SIMPLE_DATE_M : SIMPLE_DATE_S);
}

static void test_layout(void)
{
    simple_date_layout_t l;

    /* S, 170 x 170 (SPEC 8.5: weekday 15,13 Bold 24; day 12,54 Bold 96; rule 16,54 138x2) */
    simple_date_layout(170, 170, false, &l);
    CHECK_INT(l.weekday_px, 24); CHECK_INT(l.weekday_x, 15); CHECK_INT(l.weekday_y, 13);
    CHECK_INT(l.day_px, 96);     CHECK_INT(l.day_x, 12);     CHECK_INT(l.day_y, 54);
    CHECK_INT(l.rule_x, 16);     CHECK_INT(l.rule_y, 54);    CHECK_INT(l.rule_w, 138);   CHECK_INT(l.rule_h, 2);
    /* no data: the same fonts and positions */
    simple_date_layout_t n;
    simple_date_layout(170, 170, true, &n);
    CHECK(memcmp(&l, &n, sizeof l) == 0);

    /* M, 250 x 200 (weekday 15,12 Bold 28; day 10,52 Bold 128; rule 16,56 218x2) */
    simple_date_layout(250, 200, false, &l);
    CHECK_INT(l.weekday_px, 28); CHECK_INT(l.weekday_x, 15); CHECK_INT(l.weekday_y, 12);
    CHECK_INT(l.day_px, 128);    CHECK_INT(l.day_x, 10);     CHECK_INT(l.day_y, 52);
    CHECK_INT(l.rule_x, 16);     CHECK_INT(l.rule_y, 56);    CHECK_INT(l.rule_w, 218);   CHECK_INT(l.rule_h, 2);
    /* no data: the weekday moves to 14,12, nothing else */
    simple_date_layout(250, 200, true, &n);
    CHECK_INT(n.weekday_x, 14);
    n.weekday_x = l.weekday_x;
    CHECK(memcmp(&l, &n, sizeof l) == 0);

    /* the rule is anchored left and right with a margin of 16: its width follows the box, in both classes, with or without data */
    static const int widths[] = { 170, 171, 200, 249, 250, 251, 300, 480, 704, 800 };
    for (size_t i = 0; i < sizeof widths / sizeof widths[0]; i++)
        for (int nodata = 0; nodata < 2; nodata++)
        {
            simple_date_layout(widths[i], 200, nodata, &l);
            CHECK_INT(l.rule_x, 16);
            CHECK_INT(l.rule_w, widths[i] - 32);
            CHECK_INT(l.rule_x + l.rule_w, widths[i] - 16);
        }
    /* a box narrower than the margins (the template's minimum is 170) has a rule of no width, never a negative one */
    for (int w = 0; w <= 34; w++)
    {
        simple_date_layout(w, 50, false, &l);
        CHECK(l.rule_w >= 0);
        CHECK(l.rule_w == (w > 32 ? w - 32 : 0));
    }
    /* nothing depends on the height but the class: the same numbers at every height of a class */
    for (int h = 200; h <= 480; h += 40)
    {
        simple_date_layout_t a, b;
        simple_date_layout(250, 200, false, &a);
        simple_date_layout(250, h, false, &b);
        CHECK(memcmp(&a, &b, sizeof a) == 0);
    }
}

static void test_view(void)
{
    simple_date_view_t v;

    /* the date of the design: Thursday 3 December 2026 */
    simple_date_view(at(2026, 12, 3, 12, 0), &v);
    CHECK(v.has_data);
    CHECK_STR(v.weekday, "Thursday");
    CHECK_STR(v.day, "03");                                  /* two digits, the zero in front */

    /* the 7 names, the days 01 to 31 (January 2027 starts on a Friday) */
    static const char *const names[7] = { "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday" };
    for (int d = 0; d < 7; d++)
    {
        simple_date_view(at(2026, 12, 7 + d, 0, 0), &v);
        CHECK_STR(v.weekday, names[d]);
    }
    for (int day = 1; day <= 31; day++)
    {
        char want[16];
        snprintf(want, sizeof want, "%02d", day);
        simple_date_view(at(2027, 1, day, 23, 59), &v);
        CHECK_STR(v.day, want);
        CHECK_STR(v.weekday, names[(4 + day - 1) % 7]);         /* 1 January 2027: Friday */
        CHECK_INT(strlen(v.day), 2);
        CHECK(v.has_data);
    }

    /* a clock that was never set: the dashes, and the limit is the one the widget always had (time(NULL) < 100000) */
    simple_date_view(0, &v);
    CHECK(!v.has_data); CHECK_STR(v.weekday, "--"); CHECK_STR(v.day, "--");
    simple_date_view(-1, &v);
    CHECK(!v.has_data); CHECK_STR(v.weekday, "--"); CHECK_STR(v.day, "--");
    simple_date_view(99999, &v);
    CHECK(!v.has_data); CHECK_STR(v.weekday, "--"); CHECK_STR(v.day, "--");
    simple_date_view(100000, &v);
    CHECK(v.has_data); CHECK_STR(v.weekday, "Friday"); CHECK_STR(v.day, "02");     /* 2 January 1970, 03:46:40 UTC */
    simple_date_view(at(2026, 12, 3, 12, 0), &v);               /* back to a date: nothing of the dashes is left */
    CHECK_STR(v.weekday, "Thursday");

    /* the texts always fit their buffers, whatever the time (a spread of times over 160 years, and the extremes of time_t) */
    for (long long t = 100000; t < 5000000000LL; t += 86400LL * 37 + 3601)
    {
        simple_date_view((time_t)t, &v);
        CHECK(v.has_data);
        CHECK(strlen(v.weekday) >= 6 && strlen(v.weekday) <= 9);
        CHECK_INT(strlen(v.day), 2);
    }
    simple_date_view((time_t)0x7fffffffffffLL, &v);              /* far past year 9999: whatever it says, it fits and is terminated */
    CHECK(strlen(v.weekday) < sizeof v.weekday && strlen(v.day) < sizeof v.day);
    simple_date_view((time_t)0x7fffffffffffffffLL, &v);          /* localtime_r() fails: the dashes */
    CHECK(!v.has_data); CHECK_STR(v.weekday, "--");

    /* local time: the same instant is two dates in two zones (JST-9: nine hours ahead of UTC; PST8: eight behind) */
    const time_t t = at(2026, 12, 3, 23, 30);                    /* 23:30 UTC on Thursday 3 */
    setenv("TZ", "JST-9", 1); tzset();
    simple_date_view(t, &v);
    CHECK_STR(v.weekday, "Friday"); CHECK_STR(v.day, "04");
    setenv("TZ", "PST8", 1); tzset();
    simple_date_view(t, &v);
    CHECK_STR(v.weekday, "Thursday"); CHECK_STR(v.day, "03");
    setenv("TZ", "UTC", 1); tzset();
    /* midnight in UTC: the minute before and the minute after */
    simple_date_view(at(2026, 12, 3, 23, 59), &v);
    CHECK_STR(v.weekday, "Thursday"); CHECK_STR(v.day, "03");
    simple_date_view(at(2026, 12, 4, 0, 0), &v);
    CHECK_STR(v.weekday, "Friday"); CHECK_STR(v.day, "04");
    /* the end of a month and of a year */
    simple_date_view(at(2026, 12, 31, 23, 59), &v);
    CHECK_STR(v.weekday, "Thursday"); CHECK_STR(v.day, "31");
    simple_date_view(at(2027, 1, 1, 0, 0), &v);
    CHECK_STR(v.weekday, "Friday"); CHECK_STR(v.day, "01");
    simple_date_view(at(2028, 2, 29, 12, 0), &v);                /* a leap day */
    CHECK_STR(v.weekday, "Tuesday"); CHECK_STR(v.day, "29");
}

int main(void)
{
    setenv("TZ", "UTC", 1);
    tzset();
    test_class();
    test_layout();
    test_view();
    printf("simple_date model: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
