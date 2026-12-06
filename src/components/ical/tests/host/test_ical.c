/* Host test of the ical component (no ESP-IDF): fixtures in fixtures/, expectations written by hand (the random
 * comparison with python-dateutil is diff_dateutil.py). Under ASan and UBSan by run.sh.
 *   test_ical <fixtures dir>
 * Exit status 0 = every check passed. The feeds are SYNTHETIC. */
#include "ical.h"
#include "ical_priv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int g_checks, g_failed;

#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_EQ(a, b) do { long long x_ = (long long)(a), y_ = (long long)(b); g_checks++; if (x_ != y_) { g_failed++; \
    printf("FAIL %s:%d: %s == %s (%lld vs %lld)\n", __FILE__, __LINE__, #a, #b, x_, y_); } } while (0)
#define CHECK_STR(a, b) do { const char *x_ = (a), *y_ = (b); g_checks++; if (strcmp(x_, y_) != 0) { g_failed++; \
    printf("FAIL %s:%d: %s == \"%s\" (got \"%s\")\n", __FILE__, __LINE__, #a, y_, x_); } } while (0)

#define PARIS "CET-1CEST,M3.5.0,M10.5.0/3"

static int64_t ut(int y, int m, int d, int h, int mi)
{
    return ical_days_from_civil(y, m, d) * 86400 + h * 3600 + mi * 60;
}

static const char *g_dir;

static char *load(const char *name, size_t *len)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", g_dir, name);
    FILE *f = fopen(path, "rb");
    if (!f)
    {
        printf("cannot open %s\n", path);
        exit(2);
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1);
    if (fread(b, 1, (size_t)n, f) != (size_t)n)
        exit(2);
    b[n] = '\0';
    fclose(f);
    *len = (size_t)n;
    return b;
}

typedef struct {
    ical_status_t   status;
    ical_stats_t    st;
    ical_event_t    ev[32];
    size_t          n;
} result_t;

static unsigned g_log_lines;
static void log_cb(void *u, const char *m)
{
    (void)u;
    g_log_lines++;
    /* a line of the log never holds a title or a place of the fixtures */
    CHECK(strstr(m, "synthetic") == NULL && strstr(m, "Planning") == NULL && strstr(m, "Stand-up") == NULL);
}

static void run_buf(char *buf, size_t len, int64_t now, int days, const char *tz, size_t max, result_t *r)
{
    ical_options_t o = { .now = now, .window_end = now + (int64_t)days * 86400, .board_tz = tz, .log = log_cb };
    memset(r, 0, sizeof(*r));
    r->status = ical_parse(buf, len, &o, r->ev, max, &r->n, &r->st);
}

static void run_file(const char *name, int64_t now, int days, const char *tz, result_t *r)
{
    size_t len;
    char *b = load(name, &len);
    run_buf(b, len, now, days, tz, 32, r);
    free(b);
}

static void expect(const result_t *r, size_t i, int64_t start, int64_t end, bool all_day, const char *summary)
{
    if (i >= r->n)
    {
        g_checks++;
        g_failed++;
        printf("FAIL event %zu missing (%s)\n", i, summary);
        return;
    }
    const ical_event_t *e = &r->ev[i];
    int bad = g_failed;
    CHECK_EQ(e->start, start);
    CHECK_EQ(e->end, end);
    CHECK_EQ(e->all_day, all_day);
    CHECK_STR(e->summary, summary);
    if (g_failed != bad)
        printf("   (event %zu)\n", i);
}

#define NOW1 ut(2026, 12, 6, 12, 0)

/* ------------------------------------------------------------------ fixtures */

static void test_weekly_exdate(void)
{
    result_t r;
    run_file("weekly_exdate.ics", NOW1, 30, PARIS, &r);
    CHECK_EQ(r.status, ICAL_OK);
    CHECK_EQ(r.n, 4);           /* Dec 14 is an EXDATE, Nov 30 and Dec 6 are over (a Monday: Dec 7 is tomorrow) */
    expect(&r, 0, ut(2026, 12, 7, 9, 0), ut(2026, 12, 7, 10, 0), false, "Weekly sync");
    expect(&r, 1, ut(2026, 12, 21, 9, 0), ut(2026, 12, 21, 10, 0), false, "Weekly sync");
    expect(&r, 2, ut(2026, 12, 28, 9, 0), ut(2026, 12, 28, 10, 0), false, "Weekly sync");
    expect(&r, 3, ut(2027, 1, 4, 9, 0), ut(2027, 1, 4, 10, 0), false, "Weekly sync");
    CHECK_STR(r.ev[0].location, "Room 1");
    CHECK_EQ(r.st.zones, 1);
    CHECK(r.st.complete);

    /* the same weekly event seen from inside Dec 7 */
    run_file("weekly_exdate.ics", ut(2026, 12, 7, 9, 30), 1, PARIS, &r);
    CHECK_EQ(r.n, 1);           /* started 09:00Z, ends 10:00Z: still on at 09:30Z */
    expect(&r, 0, ut(2026, 12, 7, 9, 0), ut(2026, 12, 7, 10, 0), false, "Weekly sync");
    run_file("weekly_exdate.ics", ut(2026, 12, 7, 10, 0), 1, PARIS, &r);
    CHECK_EQ(r.n, 0);           /* end time reached: over */
}

static void test_moved_occurrence(void)
{
    result_t r;
    run_file("moved_occurrence.ics", NOW1, 21, PARIS, &r);
    CHECK_EQ(r.status, ICAL_OK);
    CHECK_EQ(r.n, 2);
    expect(&r, 0, ut(2026, 12, 10, 15, 0), ut(2026, 12, 10, 16, 0), false, "Moved review");
    expect(&r, 1, ut(2026, 12, 23, 13, 0), ut(2026, 12, 23, 14, 0), false, "Review");
    CHECK_EQ(r.st.overrides, 2);
    CHECK_EQ(r.st.cancelled, 1);
}

static void test_allday(void)
{
    result_t r;
    run_file("allday_multi.ics", NOW1, 14, PARIS, &r);
    CHECK_EQ(r.status, ICAL_OK);
    CHECK_EQ(r.n, 4);
    expect(&r, 0, ut(2026, 12, 4, 23, 0), ut(2026, 12, 8, 23, 0), true, "Trip");
    expect(&r, 1, ut(2026, 12, 5, 23, 0), ut(2026, 12, 6, 23, 0), true, "Today only");
    expect(&r, 2, ut(2026, 12, 9, 23, 0), ut(2026, 12, 10, 23, 0), true, "No end date");
    expect(&r, 3, ut(2026, 12, 10, 23, 0), ut(2026, 12, 12, 23, 0), true, "Two days by duration");

    /* all day, in a zone west of UTC: midnight of the board zone, not of UTC */
    run_file("allday_multi.ics", NOW1, 1, "EST5EDT,M3.2.0,M11.1.0", &r);
    expect(&r, 0, ut(2026, 12, 5, 5, 0), ut(2026, 12, 9, 5, 0), true, "Trip");
}

static void test_tz_dst(void)
{
    result_t r;
    run_file("tz_dst.ics", ut(2027, 3, 20, 12, 0), 21, PARIS, &r);
    CHECK_EQ(r.status, ICAL_OK);
    expect(&r, 0, ut(2027, 3, 26, 13, 0), ut(2027, 3, 26, 14, 0), false, "New York Friday");   /* EDT since Mar 14 */
    expect(&r, 1, ut(2027, 3, 27, 9, 0), ut(2027, 3, 27, 10, 0), false, "Paris Saturday");     /* CET */
    expect(&r, 2, ut(2027, 3, 28, 1, 30), ut(2027, 3, 28, 1, 30), false, "In the gap");        /* 02:30 does not exist: 03:30 CEST */
    expect(&r, 3, ut(2027, 4, 2, 13, 0), ut(2027, 4, 2, 14, 0), false, "New York Friday");
    expect(&r, 4, ut(2027, 4, 3, 8, 0), ut(2027, 4, 3, 9, 0), false, "Paris Saturday");        /* CEST: one hour earlier in UTC */
    expect(&r, 5, ut(2027, 4, 9, 13, 0), ut(2027, 4, 9, 14, 0), false, "New York Friday");
    expect(&r, 6, ut(2027, 4, 10, 8, 0), ut(2027, 4, 10, 9, 0), false, "Paris Saturday");
    CHECK_EQ(r.n, 7);
    CHECK_EQ(r.st.zones, 2);
    CHECK_EQ(r.st.unknown_tzid, 0);

    run_file("tz_dst.ics", ut(2027, 3, 10, 12, 0), 7, PARIS, &r);
    expect(&r, 0, ut(2027, 3, 12, 14, 0), ut(2027, 3, 12, 15, 0), false, "New York Friday");   /* EST: before Mar 14 */
    expect(&r, 1, ut(2027, 3, 13, 9, 0), ut(2027, 3, 13, 10, 0), false, "Paris Saturday");
    CHECK_EQ(r.n, 2);

    run_file("tz_dst.ics", ut(2027, 10, 30, 12, 0), 3, PARIS, &r);
    CHECK_EQ(r.n, 1);           /* 02:30 happens twice: the first one (CEST, 00:30Z); it ends at 03:30 CET = 02:30Z */
    expect(&r, 0, ut(2027, 10, 31, 0, 30), ut(2027, 10, 31, 2, 30), false, "In the overlap");
}

static void test_until_count(void)
{
    result_t r;
    run_file("until_count.ics", NOW1, 40, PARIS, &r);
    CHECK_EQ(r.status, ICAL_OK);
    CHECK_EQ(r.n, 9);
    expect(&r, 0, ut(2026, 12, 7, 9, 0), ut(2026, 12, 7, 9, 30), false, "Daily three times");
    expect(&r, 1, ut(2026, 12, 8, 9, 0), ut(2026, 12, 8, 9, 30), false, "Daily three times");
    expect(&r, 2, ut(2026, 12, 8, 18, 0), ut(2026, 12, 8, 19, 0), false, "Weekly until");
    expect(&r, 3, ut(2026, 12, 8, 20, 0), ut(2026, 12, 8, 21, 0), false, "Second Tuesday");
    expect(&r, 4, ut(2026, 12, 9, 9, 0), ut(2026, 12, 9, 9, 30), false, "Daily three times");
    expect(&r, 5, ut(2026, 12, 11, 23, 0), ut(2026, 12, 12, 23, 0), true, "Yearly all day");
    expect(&r, 6, ut(2026, 12, 15, 18, 0), ut(2026, 12, 15, 19, 0), false, "Weekly until");    /* UNTIL is inclusive, no 22nd */
    expect(&r, 7, ut(2026, 12, 31, 12, 0), ut(2026, 12, 31, 13, 0), false, "Day 31");           /* no Nov 31, no Jan 31 in the window */
    expect(&r, 8, ut(2026, 12, 31, 12, 0), ut(2026, 12, 31, 13, 0), false, "Last weekday");     /* same time: the order of the feed */
    CHECK_EQ(r.st.in_window, 9);
}

static void test_no_vevent_and_truncated(void)
{
    result_t r;
    run_file("no_vevent.ics", NOW1, 7, PARIS, &r);
    CHECK_EQ(r.status, ICAL_OK);
    CHECK_EQ(r.n, 0);
    CHECK_EQ(r.st.vevents, 0);
    CHECK(r.st.complete);

    run_file("truncated.ics", NOW1, 7, PARIS, &r);
    CHECK_EQ(r.status, ICAL_ERR_TRUNCATED);
    CHECK_EQ(r.n, 2);
    CHECK(!r.st.complete);
    expect(&r, 0, ut(2026, 12, 8, 9, 0), ut(2026, 12, 8, 10, 0), false, "Complete one");
    expect(&r, 1, ut(2026, 12, 9, 9, 0), ut(2026, 12, 9, 10, 0), false, "Complete two");
}

static void test_unsupported(void)
{
    result_t r;
    run_file("unsupported_rules.ics", NOW1, 10, PARIS, &r);
    CHECK_EQ(r.status, ICAL_OK);
    CHECK_EQ(r.st.skipped_series, 4);
    CHECK_EQ(r.n, 1);           /* nothing of a series that is not understood: neither its first nor its other days */
    expect(&r, 0, ut(2026, 12, 11, 9, 0), ut(2026, 12, 11, 10, 0), false, "Plain event");
}

static void test_misc_text(void)
{
    result_t r;
    run_file("misc_text.ics", NOW1, 10, PARIS, &r);
    CHECK_EQ(r.status, ICAL_OK);
    CHECK_EQ(r.n, 11);
    expect(&r, 0, ut(2026, 12, 6, 11, 0), ut(2026, 12, 6, 13, 0), false, "In progress");       /* started, not over */
    expect(&r, 1, ut(2026, 12, 8, 9, 0), ut(2026, 12, 8, 10, 0), false, "Long title that is folded in the middle");
    CHECK_STR(r.ev[1].location, "Rue de la Paix, Lille");
    expect(&r, 2, ut(2026, 12, 8, 11, 0), ut(2026, 12, 8, 12, 0), false, "Lunch, with Anna; \\  second line");
    expect(&r, 3, ut(2026, 12, 8, 13, 0), ut(2026, 12, 8, 14, 0), false, "Caf\xc3\xa9 d\xc3\xa9jeuner \xe6\x97\xa5\xe6\x9c\xac");
    CHECK_EQ(strlen(r.ev[4].summary), 126);     /* 100 characters of 2 bytes cut at 127 bytes: 63 characters */
    CHECK(strncmp(r.ev[4].summary, "\xc3\xa9\xc3\xa9", 4) == 0);
    expect(&r, 5, ut(2026, 12, 8, 17, 0), ut(2026, 12, 8, 18, 0), false, "Bad ? byte ?");
    expect(&r, 6, ut(2026, 12, 9, 13, 0), ut(2026, 12, 9, 14, 0), false, "Floating time");     /* board zone, CET */
    expect(&r, 7, ut(2026, 12, 9, 17, 0), ut(2026, 12, 9, 18, 30), false, "By duration");
    expect(&r, 8, ut(2026, 12, 10, 17, 0), ut(2026, 12, 10, 18, 0), false, "Zone with no block");
    CHECK_EQ(r.st.unknown_tzid, 2);
    expect(&r, 9, ut(2026, 12, 11, 20, 0), ut(2026, 12, 11, 20, 0), false, "No end, no duration");
    expect(&r, 10, ut(2026, 12, 12, 9, 0), ut(2026, 12, 12, 10, 0), false, "Lower case names");  /* the VALARM text is not the title */
    CHECK_EQ(r.st.cancelled, 1);
}

static void test_google_style(void)
{
    result_t r;
    run_file("google_style.ics", NOW1, 30, PARIS, &r);
    CHECK_EQ(r.status, ICAL_OK);
    CHECK_EQ(r.n, 12);
    expect(&r, 0, ut(2026, 12, 7, 8, 0), ut(2026, 12, 7, 9, 0), false, "Planning meeting");
    CHECK_STR(r.ev[0].location, "Somewhere, Nowhere");
    expect(&r, 1, ut(2026, 12, 7, 8, 30), ut(2026, 12, 7, 9, 30), false, "Stand-up");
    expect(&r, 2, ut(2026, 12, 9, 7, 0), ut(2026, 12, 9, 8, 0), false,
            "A very long title that Google folds at seventy-five characters in the feed, which is what a long event looks like");
    expect(&r, 3, ut(2026, 12, 11, 23, 0), ut(2026, 12, 12, 23, 0), true, "Anniversary");
    expect(&r, 4, ut(2026, 12, 14, 8, 30), ut(2026, 12, 14, 9, 30), false, "Stand-up (moved)");
    expect(&r, 5, ut(2026, 12, 17, 8, 30), ut(2026, 12, 17, 9, 30), false, "Stand-up");         /* Thursday Dec 10 is an EXDATE */
    expect(&r, 6, ut(2026, 12, 21, 8, 30), ut(2026, 12, 21, 9, 30), false, "Stand-up");
    expect(&r, 7, ut(2026, 12, 23, 23, 0), ut(2026, 12, 27, 23, 0), true, "Holidays");
    expect(&r, 8, ut(2026, 12, 24, 8, 30), ut(2026, 12, 24, 9, 30), false, "Stand-up");
    expect(&r, 11, ut(2027, 1, 4, 8, 30), ut(2027, 1, 4, 9, 30), false, "Stand-up");
    CHECK_EQ(r.st.cancelled, 1);
    CHECK_EQ(r.st.skipped_series, 0);
    CHECK_EQ(r.st.invalid, 0);

    /* max_events: the first ones only */
    size_t len;
    char *b = load("google_style.ics", &len);
    result_t r2;
    run_buf(b, len, NOW1, 30, PARIS, 5, &r2);
    CHECK_EQ(r2.n, 5);
    CHECK_EQ(r2.st.in_window, 12);
    CHECK_EQ(r2.ev[4].start, ut(2026, 12, 14, 8, 30));
    free(b);

    /* a board in another zone moves the all-day events, not the events in UTC or with a TZID */
    run_file("google_style.ics", NOW1, 30, "EST5EDT,M3.2.0,M11.1.0", &r);
    expect(&r, 0, ut(2026, 12, 7, 8, 0), ut(2026, 12, 7, 9, 0), false, "Planning meeting");
    expect(&r, 3, ut(2026, 12, 12, 5, 0), ut(2026, 12, 13, 5, 0), true, "Anniversary");
}

static void test_vtz_rdate(void)
{
    result_t r;
    /* a zone given by RDATE lists, as some producers do; the board zone is UTC here so that nothing hides a wrong read */
    size_t len;
    char *b = load("vtz_rdate.ics", &len);
    run_buf(b, len, ut(2026, 1, 1, 0, 0), 800, "UTC0", 32, &r);
    free(b);
    CHECK_EQ(r.status, ICAL_OK);
    CHECK_EQ(r.n, 5);
    CHECK_EQ(r.st.zones, 1);
    CHECK_EQ(r.st.unknown_tzid, 0);
    expect(&r, 0, ut(2026, 1, 15, 11, 0), ut(2026, 1, 15, 12, 0), false, "Before the first change");   /* +01:00 */
    expect(&r, 1, ut(2026, 7, 1, 10, 0), ut(2026, 7, 1, 11, 0), false, "Summer 2026");                 /* +02:00 */
    expect(&r, 2, ut(2026, 12, 1, 11, 0), ut(2026, 12, 1, 12, 0), false, "Winter 2026");
    expect(&r, 3, ut(2027, 7, 1, 10, 0), ut(2027, 7, 1, 11, 0), false, "Summer 2027");
    expect(&r, 4, ut(2027, 12, 1, 11, 0), ut(2027, 12, 1, 12, 0), false, "After the last change");
}

static void test_this_and_future(void)
{
    char feed[] =
        "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:s@x\r\nDTSTART:20261207T090000Z\r\nDTEND:20261207T100000Z\r\n"
        "RRULE:FREQ=WEEKLY\r\nSUMMARY:Old\r\nEND:VEVENT\r\n"
        "BEGIN:VEVENT\r\nUID:s@x\r\nRECURRENCE-ID;RANGE=THISANDFUTURE:20261214T090000Z\r\n"
        "DTSTART:20261215T100000Z\r\nDTEND:20261215T110000Z\r\nSUMMARY:New\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
    result_t r;
    run_buf(feed, strlen(feed), NOW1, 30, "UTC0", 32, &r);
    /* Dec 7 as before; the master is silent from Dec 14 on (the later days of the new series are not computed) */
    CHECK_EQ(r.n, 2);
    expect(&r, 0, ut(2026, 12, 7, 9, 0), ut(2026, 12, 7, 10, 0), false, "Old");
    expect(&r, 1, ut(2026, 12, 15, 10, 0), ut(2026, 12, 15, 11, 0), false, "New");
}

static void test_bad_input(void)
{
    result_t r;
    char html[] = "<html><body>Sign in to continue</body></html>";
    run_buf(html, strlen(html), NOW1, 7, PARIS, 16, &r);
    CHECK_EQ(r.status, ICAL_ERR_NOT_ICAL);
    char empty[] = "";
    run_buf(empty, 0, NOW1, 7, PARIS, 16, &r);
    CHECK_EQ(r.status, ICAL_ERR_NOT_ICAL);
    char only[] = "BEGIN:VCALENDAR\nEND:VCALENDAR";
    run_buf(only, strlen(only), NOW1, 7, PARIS, 16, &r);
    CHECK_EQ(r.status, ICAL_OK);        /* no final newline, no CR: still a calendar */
    CHECK_EQ(r.n, 0);

    ical_options_t o = { .now = 10, .window_end = 5 };
    size_t n;
    ical_event_t ev[2];
    CHECK_EQ(ical_parse(only, strlen(only), &o, ev, 2, &n, NULL), ICAL_ERR_ARG);
    o.window_end = 100;
    CHECK_EQ(ical_parse(NULL, 0, &o, ev, 2, &n, NULL), ICAL_ERR_ARG);
    CHECK_EQ(ical_parse(only, strlen(only), &o, ev, 0, &n, NULL), ICAL_ERR_ARG);
    CHECK_EQ(ical_parse(only, strlen(only), &o, NULL, 2, &n, NULL), ICAL_ERR_ARG);
}

/* ------------------------------------------------------------------ a huge feed */

static void test_huge(void)
{
    const size_t big_desc = 1500000;
    const int events = 12000;
    size_t cap = (size_t)events * 230 + big_desc * 2 + 20000;
    char *b = malloc(cap + 1), *w = b;
    w += sprintf(w, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n");
    for (int i = 0; i < events; i++)
    {
        int64_t s = ut(2012, 1, 1, 10, 0) + (int64_t)i * 86400;
        int y, m, d;
        ical_civil_from_days(s / 86400, &y, &m, &d);
        w += sprintf(w, "BEGIN:VEVENT\r\nUID:huge-%d@synthetic.invalid\r\nDTSTART:%04d%02d%02dT100000Z\r\n"
                "DTEND:%04d%02d%02dT110000Z\r\nSUMMARY:Event number %d of a long calendar\r\nLOCATION:Somewhere\r\nEND:VEVENT\r\n",
                i, y, m, d, y, m, d, i);
    }
    for (int i = 0; i < 20; i++)
        w += sprintf(w, "BEGIN:VEVENT\r\nUID:daily-%d@synthetic.invalid\r\nDTSTART:20100101T200000Z\r\nDTEND:20100101T210000Z\r\n"
                "RRULE:FREQ=DAILY\r\nSUMMARY:Daily %d\r\nEND:VEVENT\r\n", i, i);
    w += sprintf(w, "BEGIN:VEVENT\r\nUID:big@synthetic.invalid\r\nDTSTART:20261207T130000Z\r\nDTEND:20261207T140000Z\r\nSUMMARY:Big description\r\nDESCRIPTION:");
    for (size_t k = 0; k < big_desc; k += 70)
        w += sprintf(w, "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\r\n ");
    w += sprintf(w, "\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n");
    const size_t len = (size_t)(w - b);

    result_t r;
    clock_t t0 = clock();
    run_buf(b, len, NOW1, 3, PARIS, 32, &r);
    double ms = 1000.0 * (double)(clock() - t0) / CLOCKS_PER_SEC;
    printf("huge feed: %zu bytes, %d events, parsed in %.0f ms (sanitizers on)\n", len, events + 21, ms);
    CHECK_EQ(r.status, ICAL_OK);
    /* the events of the long calendar run to 2012 + 12000 days = 2044: one a day, 10:00Z (Dec 7, 8, 9 are in the
     * window, and Dec 6 10:00Z is over), plus 20 daily rules at 20:00Z for Dec 6, 7, 8, plus the big one */
    CHECK_EQ(r.st.in_window, 3 + 60 + 1);
    CHECK_EQ(r.n, 32);
    CHECK_EQ(r.st.vevents, events + 21);
    free(b);
}

/* ------------------------------------------------------------------ truncation and mutation of every fixture */

static void fuzz_one(const char *name)
{
    size_t len;
    char *src = load(name, &len);
    char *buf = malloc(len + 1);
    result_t r;
    unsigned seed = 12345;
    /* cut at every length */
    for (size_t cut = 0; cut <= len; cut += (len > 4000 ? 7 : 1))
    {
        memcpy(buf, src, cut);
        buf[cut] = '\0';
        run_buf(buf, cut, NOW1, 30, PARIS, 16, &r);
        CHECK(r.status == ICAL_OK || r.status == ICAL_ERR_TRUNCATED || r.status == ICAL_ERR_NOT_ICAL);
    }
    /* random changes of a few bytes */
    for (int it = 0; it < 1500; it++)
    {
        memcpy(buf, src, len);
        buf[len] = '\0';
        for (int k = 0; k < 1 + it % 6; k++)
        {
            seed = seed * 1103515245u + 12345u;
            size_t pos = (seed >> 8) % len;
            seed = seed * 1103515245u + 12345u;
            static const char pool[] = ":;=,\r\n \tZTP0123456789-+/\\\"DURATIONEVENTRULE";
            buf[pos] = (it % 3 == 0) ? (char)(seed >> 16) : pool[(seed >> 16) % (sizeof(pool) - 1)];
        }
        run_buf(buf, len, NOW1, 30, PARIS, 16, &r);
        CHECK(r.status != ICAL_ERR_ARG && r.status != ICAL_ERR_NOMEM);
    }
    free(buf);
    free(src);
}

/* ------------------------------------------------------------------ zones against the C library of the host */

static void test_posix_against_libc(void)
{
    static const char *const tzs[] = {
        PARIS, "EST5EDT,M3.2.0,M11.1.0", "AEST-10AEDT,M10.1.0,M4.1.0/3", "IST-5:30", "UTC0", "<+0330>-3:30",
        "GMT0BST,M3.5.0/1,M10.5.0", "NZST-12NZDT,M9.5.0,M4.1.0/3", "PST8PDT,M3.2.0,M11.1.0", "<-03>3<-02>,M3.5.0/-2,M10.5.0/-1",
    };
    long compared = 0, bad = 0;
    for (size_t t = 0; t < sizeof(tzs) / sizeof(tzs[0]); t++)
    {
        ical_zone_t z;
        memset(&z, 0, sizeof(z));
        if (!ical_posix_parse(tzs[t], &z.posix))
        {
            /* the board refuses negative rule hours: not read here either */
            CHECK(strchr(tzs[t], '-') != NULL && strstr(tzs[t], "/-") != NULL);
            continue;
        }
        z.kind = ICAL_ZONE_POSIX;
        setenv("TZ", tzs[t], 1);
        tzset();
        for (int64_t u = ut(1999, 1, 1, 0, 0); u < ut(2046, 1, 1, 0, 0); u += 3 * 3600 + 1234)
        {
            time_t tt = (time_t)u;
            struct tm tm;
            localtime_r(&tt, &tm);
            compared++;
            if (ical_zone_offset_at(&z, u) != (int)tm.tm_gmtoff)
            {
                if (bad++ < 5)
                    printf("zone %s: %lld offset %d, libc %ld\n", tzs[t], (long long)u, ical_zone_offset_at(&z, u), tm.tm_gmtoff);
            }
        }
        /* around the changes: every 7 minutes over 3 days around each rule date of 2026 and 2027 */
        for (int y = 2026; y <= 2027; y++)
            for (int m = 1; m <= 12; m++)
                for (int64_t u = ut(y, m, 1, 0, 0); u < ut(y, m, 1, 0, 0) + 31 * 86400; u += 1800 * 5 + 7)
                {
                    time_t tt = (time_t)u;
                    struct tm tm;
                    localtime_r(&tt, &tm);
                    compared++;
                    if (ical_zone_offset_at(&z, u) != (int)tm.tm_gmtoff)
                        bad++;
                }
    }
    unsetenv("TZ");
    tzset();
    printf("POSIX zones: %ld instants compared with the C library of the host, %ld different\n", compared, bad);
    CHECK_EQ(bad, 0);
}

static void test_local_to_utc(void)
{
    ical_zone_t z;
    memset(&z, 0, sizeof(z));
    CHECK(ical_posix_parse(PARIS, &z.posix));
    z.kind = ICAL_ZONE_POSIX;
    /* 2026-03-29: 02:00 CET -> 03:00 CEST; 2026-10-25: 03:00 CEST -> 02:00 CET */
    CHECK_EQ(ical_zone_local_to_utc(&z, ut(2026, 3, 29, 1, 59)), ut(2026, 3, 29, 0, 59));
    CHECK_EQ(ical_zone_local_to_utc(&z, ut(2026, 3, 29, 2, 30)), ut(2026, 3, 29, 1, 30));    /* in the gap: offset before */
    CHECK_EQ(ical_zone_local_to_utc(&z, ut(2026, 3, 29, 3, 0)), ut(2026, 3, 29, 1, 0));
    CHECK_EQ(ical_zone_local_to_utc(&z, ut(2026, 10, 25, 1, 59)), ut(2026, 10, 24, 23, 59));
    CHECK_EQ(ical_zone_local_to_utc(&z, ut(2026, 10, 25, 2, 30)), ut(2026, 10, 25, 0, 30));  /* twice: the first */
    CHECK_EQ(ical_zone_local_to_utc(&z, ut(2026, 10, 25, 3, 0)), ut(2026, 10, 25, 2, 0));
    /* round trip everywhere except in the gap */
    long bad = 0;
    for (int64_t w = ut(2026, 1, 1, 0, 0); w < ut(2028, 1, 1, 0, 0); w += 1800)
    {
        int64_t u = ical_zone_local_to_utc(&z, w);
        if (u + ical_zone_offset_at(&z, u) != w)
        {
            /* only the hour that does not exist */
            int y, m, d;
            ical_civil_from_days(w / 86400, &y, &m, &d);
            if (!(m == 3 && w % 86400 >= 7200 && w % 86400 < 10800))
                bad++;
        }
    }
    CHECK_EQ(bad, 0);
}

static void test_rrule(void)
{
    ical_rrule_t r;
    const char *why = "";
#define PARSE(s) ical_rrule_parse(s, strlen(s), &r, &why)
    CHECK_EQ(PARSE("FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,WE;COUNT=10;WKST=SU"), ICAL_RR_OK);
    CHECK_EQ(r.interval, 2);
    CHECK_EQ(r.count, 10);
    CHECK_EQ(r.nbyday, 2);
    CHECK_EQ(r.wkst, 0);
    CHECK_EQ(PARSE("FREQ=MONTHLY;BYDAY=-1FR;UNTIL=20271231T000000Z"), ICAL_RR_OK);
    CHECK_EQ(r.until_kind, ICAL_UNTIL_UTC);
    CHECK_EQ(r.byday[0].ord, -1);
    CHECK_EQ(PARSE("freq=daily"), ICAL_RR_OK);
    CHECK_EQ(PARSE("FREQ=HOURLY"), ICAL_RR_UNSUPPORTED);
    CHECK_EQ(PARSE("FREQ=SECONDLY;INTERVAL=5"), ICAL_RR_UNSUPPORTED);
    CHECK_EQ(PARSE("FREQ=YEARLY;BYWEEKNO=20"), ICAL_RR_UNSUPPORTED);
    CHECK_EQ(PARSE("FREQ=YEARLY;BYYEARDAY=100"), ICAL_RR_UNSUPPORTED);
    CHECK_EQ(PARSE("FREQ=DAILY;BYHOUR=9"), ICAL_RR_UNSUPPORTED);
    CHECK_EQ(PARSE("FREQ=WEEKLY;BYDAY=2MO"), ICAL_RR_UNSUPPORTED);
    CHECK_EQ(PARSE("FREQ=YEARLY;BYDAY=20MO"), ICAL_RR_UNSUPPORTED);
    CHECK_EQ(PARSE("FREQ=YEARLY;BYDAY=2MO"), ICAL_RR_UNSUPPORTED);          /* a rank of the year, not of a month */
    CHECK_EQ(PARSE("FREQ=YEARLY;BYMONTH=3;BYDAY=2SU"), ICAL_RR_OK);
    CHECK_EQ(PARSE("FREQ=WEEKLY;BYMONTHDAY=3"), ICAL_RR_UNSUPPORTED);
    CHECK_EQ(PARSE("FREQ=WEEKLY;X-FUTURE=1"), ICAL_RR_UNSUPPORTED);
    CHECK_EQ(PARSE("INTERVAL=2"), ICAL_RR_INVALID);
    CHECK_EQ(PARSE("FREQ=DAILY;INTERVAL=0"), ICAL_RR_INVALID);
    CHECK_EQ(PARSE("FREQ=DAILY;COUNT=abc"), ICAL_RR_INVALID);
    CHECK_EQ(PARSE("FREQ=DAILY;UNTIL=2027"), ICAL_RR_INVALID);
    CHECK_EQ(PARSE("FREQ=MONTHLY;BYMONTHDAY=0"), ICAL_RR_INVALID);
    CHECK_EQ(PARSE("FREQ=WEEKLY;BYDAY=XX"), ICAL_RR_INVALID);
    CHECK_EQ(PARSE("FREQ"), ICAL_RR_INVALID);
    CHECK(why[0] != '\0');
}

typedef struct { int64_t days[64]; int n; int limit; } days_t;
static bool collect_cb(void *u, int64_t day)
{
    days_t *d = u;
    d->days[d->n++] = day;
    return d->n < d->limit;
}

static void gen(const char *rule, int y, int m, int dd, int limit, days_t *out)
{
    ical_rrule_t r;
    const char *why;
    int32_t scratch[372];
    out->n = 0;
    out->limit = limit;
    if (ical_rrule_parse(rule, strlen(rule), &r, &why) != ICAL_RR_OK)
    {
        out->n = -1;
        return;
    }
    ical_rrule_generate(&r, ical_days_from_civil(y, m, dd), 0, scratch, 372, collect_cb, out);
}

static void test_generator(void)
{
    days_t d;
    int y, m, dd;
    /* the 29th of February, the 31st, the last day, leap years */
    gen("FREQ=YEARLY", 2024, 2, 29, 3, &d);
    CHECK_EQ(d.n, 3);
    ical_civil_from_days(d.days[1], &y, &m, &dd);
    CHECK(y == 2028 && m == 2 && dd == 29);
    gen("FREQ=MONTHLY;BYMONTHDAY=31", 2026, 1, 31, 5, &d);
    ical_civil_from_days(d.days[1], &y, &m, &dd);
    CHECK(y == 2026 && m == 3 && dd == 31);         /* no February 31 */
    gen("FREQ=MONTHLY;BYMONTHDAY=-1", 2026, 1, 31, 4, &d);
    ical_civil_from_days(d.days[1], &y, &m, &dd);
    CHECK(y == 2026 && m == 2 && dd == 28);
    ical_civil_from_days(d.days[3], &y, &m, &dd);
    CHECK(y == 2026 && m == 4 && dd == 30);
    gen("FREQ=MONTHLY;BYDAY=2TU", 2026, 12, 8, 3, &d);
    ical_civil_from_days(d.days[1], &y, &m, &dd);
    CHECK(y == 2027 && m == 1 && dd == 12);
    gen("FREQ=MONTHLY;BYDAY=-1SU", 2026, 11, 29, 2, &d);
    ical_civil_from_days(d.days[1], &y, &m, &dd);
    CHECK(y == 2026 && m == 12 && dd == 27);
    gen("FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,FR", 2026, 12, 4, 4, &d);   /* DTSTART a Friday: the Monday of that week is before it */
    ical_civil_from_days(d.days[0], &y, &m, &dd);
    CHECK(y == 2026 && m == 12 && dd == 4);
    ical_civil_from_days(d.days[1], &y, &m, &dd);
    CHECK(y == 2026 && m == 12 && dd == 14);        /* every other week: the week of Dec 7 is skipped, no, Dec 14 is two weeks from Dec 7's... */
    gen("FREQ=DAILY;COUNT=5;BYDAY=SA,SU", 2026, 12, 5, 10, &d);
    CHECK_EQ(d.n, 5);
    gen("FREQ=YEARLY;BYMONTH=2;BYMONTHDAY=30", 2026, 2, 28, 3, &d);   /* never matches: ends, does not loop for ever */
    CHECK_EQ(d.n, 0);
}

/* A real Google feed (21 events, 25 KB), anonymised: titles, places, guests, descriptions, the vendor X- lines and the
 * address of the feed are gone; the structure and the dates are the real ones (a weekly series in the zone Europe/Paris
 * that ended in 2017, three moved occurrences whose master is not in the feed, a one-day all-day event, singles). The
 * expectations of the weekly series come from python-dateutil and zoneinfo, the others from reading the file. */
static void test_real_feed(void)
{
    result_t r;
    run_file("real_feed_anonymised.ics", NOW1, 90, PARIS, &r);
    CHECK_EQ(r.status, ICAL_OK);
    CHECK_EQ(r.st.vevents, 21);
    CHECK_EQ(r.st.invalid, 0);
    CHECK_EQ(r.st.zones, 1);
    CHECK_EQ(r.st.skipped_series, 0);
    CHECK(r.st.complete);
    CHECK_EQ(r.n, 2);
    expect(&r, 0, ut(2026, 12, 7, 13, 30), ut(2026, 12, 7, 14, 30), false, "Event 03");
    expect(&r, 1, ut(2026, 12, 8, 14, 30), ut(2026, 12, 8, 15, 30), false, "Event 04");

    /* the weekly series (Sun, Tue, Thu 23:00 Paris, one hour) across the change to summer time of 2016-03-27 */
    run_file("real_feed_anonymised.ics", ut(2016, 3, 20, 12, 0), 14, PARIS, &r);
    CHECK_EQ(r.n, 6);
    expect(&r, 0, ut(2016, 3, 20, 22, 0), ut(2016, 3, 20, 23, 0), false, "Event 15");
    expect(&r, 1, ut(2016, 3, 22, 22, 0), ut(2016, 3, 22, 23, 0), false, "Event 15");
    expect(&r, 2, ut(2016, 3, 24, 22, 0), ut(2016, 3, 24, 23, 0), false, "Event 15");
    expect(&r, 3, ut(2016, 3, 27, 21, 0), ut(2016, 3, 27, 22, 0), false, "Event 15");
    expect(&r, 4, ut(2016, 3, 29, 21, 0), ut(2016, 3, 29, 22, 0), false, "Event 15");
    expect(&r, 5, ut(2016, 3, 31, 21, 0), ut(2016, 3, 31, 22, 0), false, "Event 15");

    /* the end of the series: UNTIL is 2017-04-11T21:00Z, that occurrence is the last one */
    run_file("real_feed_anonymised.ics", ut(2017, 4, 5, 12, 0), 15, PARIS, &r);
    CHECK_EQ(r.n, 3);
    expect(&r, 0, ut(2017, 4, 6, 21, 0), ut(2017, 4, 6, 22, 0), false, "Event 15");
    expect(&r, 1, ut(2017, 4, 9, 21, 0), ut(2017, 4, 9, 22, 0), false, "Event 15");
    expect(&r, 2, ut(2017, 4, 11, 21, 0), ut(2017, 4, 11, 22, 0), false, "Event 15");

    /* the same series seen from another zone: the time of day follows Paris, not the board */
    run_file("real_feed_anonymised.ics", ut(2016, 3, 20, 12, 0), 14, "EST5EDT,M3.2.0,M11.1.0", &r);
    CHECK_EQ(r.n, 6);
    expect(&r, 3, ut(2016, 3, 27, 21, 0), ut(2016, 3, 27, 22, 0), false, "Event 15");

    /* a moved occurrence whose master is not in the feed is listed as it stands, once */
    run_file("real_feed_anonymised.ics", ut(2024, 4, 5, 6, 0), 1, PARIS, &r);
    CHECK_EQ(r.n, 1);
    CHECK_EQ(r.ev[0].start, ut(2024, 4, 5, 8, 0));
    CHECK_EQ(r.ev[0].end, ut(2024, 4, 5, 9, 0));

    /* the all-day event of 2018-04-07 (one day) */
    run_file("real_feed_anonymised.ics", ut(2018, 4, 6, 12, 0), 3, PARIS, &r);
    CHECK_EQ(r.n, 1);
    CHECK(r.ev[0].all_day);
    CHECK_EQ(r.ev[0].end - r.ev[0].start, 86400);
}

int main(int argc, char **argv)
{
    g_dir = argc > 1 ? argv[1] : "fixtures";
    test_weekly_exdate();
    test_moved_occurrence();
    test_allday();
    test_tz_dst();
    test_until_count();
    test_no_vevent_and_truncated();
    test_unsupported();
    test_misc_text();
    test_google_style();
    test_real_feed();
    test_vtz_rdate();
    test_this_and_future();
    test_bad_input();
    test_rrule();
    test_generator();
    test_posix_against_libc();
    test_local_to_utc();
    test_huge();
    static const char *const fz[] = { "google_style.ics", "misc_text.ics", "tz_dst.ics", "until_count.ics", "moved_occurrence.ics", "real_feed_anonymised.ics" };
    for (size_t i = 0; i < sizeof(fz) / sizeof(fz[0]); i++)
        fuzz_one(fz[i]);
    printf("%d checks, %d failed, %u log lines\n", g_checks, g_failed, g_log_lines);
    return g_failed ? 1 : 0;
}
