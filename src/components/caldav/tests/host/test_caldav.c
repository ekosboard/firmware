/* Host test of the caldav component (no ESP-IDF): the request, the reading of a multistatus answer in place, and that
 * answer through the ical component, i.e. what apple_calendar shows. Under ASan and UBSan by run.sh.
 *   test_caldav <fixtures dir of caldav> <fixtures dir of ical>
 * The two groups that matter for "apple_calendar shows what google_calendar shows":
 *   - the .xml fixtures: answers shaped like those of iCloud (CDATA), Nextcloud / SabreDAV (escaped, &#13;), and a server that
 *     indents, with the events expected by hand (series and moved occurrences, zones, all-day, floating, UTC, cancelled);
 *   - every .ics of the ical component (the sets google_calendar is tested with), cut into CalDAV objects the way servers
 *     do it (one per UID, or one per VEVENT: a series and its modified occurrences in different answers), carried by both
 *     encodings, must give the very events the feed itself gives, at 21 dates and zones.
 * The calendars are SYNTHETIC. Exit status 0 = every check passed. */
#include "caldav.h"
#include "ical.h"
#include "ical_priv.h"
#include "ics_to_caldav.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static const char *g_dir, *g_ical_dir;

static char *load_in(const char *dir, const char *name, size_t *len)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    if (!f)
    {
        printf("cannot open %s\n", path);
        exit(2);
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1);                /* exact size: ASan sees any byte written past the end */
    if (fread(b, 1, (size_t)n, f) != (size_t)n)
        exit(2);
    b[n] = '\0';
    fclose(f);
    *len = (size_t)n;
    return b;
}

static char *dupn(const char *s, size_t *len)
{
    *len = strlen(s);
    char *b = malloc(*len + 1);
    memcpy(b, s, *len + 1);
    return b;
}

/* ------------------------------------------------------------------ the answer, read in place */

static caldav_status_t extract(const char *xml, char **text, size_t *tlen, caldav_extract_stats_t *st)
{
    size_t len;
    char *b = dupn(xml, &len);
    const caldav_status_t s = caldav_extract_calendars(b, len, tlen, st);
    *text = b;
    return s;
}

static void expect_text(const char *xml, const char *want, unsigned blocks, unsigned empty)
{
    char *t;
    size_t n;
    caldav_extract_stats_t st;
    const caldav_status_t s = extract(xml, &t, &n, &st);
    CHECK_EQ(s, CALDAV_OK);
    if (s == CALDAV_OK)
    {
        CHECK_EQ(n, strlen(want));
        CHECK_EQ(t[n], '\0');
        CHECK(n == strlen(want) && memcmp(t, want, n) == 0);
        if (strcmp(t, want) != 0)
            printf("  got  [%s]\n  want [%s]\n", t, want);
        CHECK_EQ(st.blocks, blocks);
        CHECK_EQ(st.empty, empty);
    }
    free(t);
}

static void test_extract_units(void)
{
    /* the plain case, the three ways a server names the element */
    expect_text("<multistatus><response><calendar-data>BEGIN:VCALENDAR\nEND:VCALENDAR</calendar-data></response></multistatus>",
            "BEGIN:VCALENDAR\nEND:VCALENDAR\r\n", 1, 0);
    expect_text("<d:multistatus xmlns:d=\"DAV:\"><d:response><C:calendar-data xmlns:C=\"urn:ietf:params:xml:ns:caldav\">A</C:calendar-data></d:response></d:multistatus>",
            "A\r\n", 1, 0);
    expect_text("<multistatus xmlns=\"DAV:\"><response><calendar-data xmlns=\"urn:ietf:params:xml:ns:caldav\">A</calendar-data></response></multistatus>",
            "A\r\n", 1, 0);
    expect_text("<ns0:multistatus xmlns:ns0=\"DAV:\"><ns0:response><ns1:calendar-data xmlns:ns1=\"x\">A</ns1:calendar-data></ns0:response></ns0:multistatus>",
            "A\r\n", 1, 0);

    /* the predefined entities and the character references, to any character */
    expect_text("<multistatus><calendar-data>&lt;&gt;&amp;&quot;&apos;|&#13;&#10;|&#x41;&#65;|&#xE9;|&#x20AC;|&#x1F600;</calendar-data></multistatus>",
            "<>&\"'|\r\n|AA|\xC3\xA9|\xE2\x82\xAC|\xF0\x9F\x98\x80\r\n", 1, 0);
    /* what is not a reference stays as it is */
    expect_text("<multistatus><calendar-data>a &bogus; b &#xZZ; c &#0; d &#; e &#x; f &amp g &#1114112; h &#55296; i & j</calendar-data></multistatus>",
            "a &bogus; b &#xZZ; c &#0; d &#; e &#x; f &amp g &#1114112; h &#55296; i & j\r\n", 1, 0);

    /* CDATA: raw, with what would be markup in it; mixed with text */
    expect_text("<multistatus><calendar-data><![CDATA[a<b>&amp;]]>&amp;<![CDATA[]]><![CDATA[c]]></calendar-data></multistatus>",
            "a<b>&amp;&c\r\n", 1, 0);
    expect_text("<multistatus><calendar-data><![CDATA[x]] ]> y]]></calendar-data></multistatus>", "x]] ]> y\r\n", 1, 0);

    /* blanks around the text of a block are not part of it (a blank at the start of a line is a fold) */
    expect_text("<multistatus><calendar-data>  \r\n\t <![CDATA[A\nB\n]]> \n  </calendar-data></multistatus>", "A\nB\r\n", 1, 0);
    expect_text("<multistatus><calendar-data>&#13;\n  A&#13;\n  </calendar-data></multistatus>", "A\r\n", 1, 0);

    /* several blocks, each ends its last line; empty ones are counted and leave nothing */
    expect_text("<multistatus><r><calendar-data>A</calendar-data></r><r><calendar-data/></r><r><calendar-data> \n </calendar-data></r>"
                "<r><calendar-data>B\r\n</calendar-data></r></multistatus>", "A\r\nB\r\n", 2, 2);
    expect_text("<multistatus></multistatus>", "", 0, 0);
    expect_text("<multistatus/>", "", 0, 0);
    expect_text("<?xml version=\"1.0\"?><multistatus xmlns=\"DAV:\"><response><href>/x</href><status>HTTP/1.1 404 Not Found</status></response></multistatus>", "", 0, 0);

    /* markup that is not an element of the answer: comments, processing instructions, a DOCTYPE, CDATA elsewhere,
     * another element inside the block, '>' in an attribute value, a self-closing root-level element */
    expect_text("<?xml version=\"1.0\"?><!DOCTYPE multistatus [ <!ELEMENT a ANY> ]><!-- <calendar-data>no</calendar-data> -->"
                "<multistatus><?pi <calendar-data> ?><x><![CDATA[<calendar-data>no</calendar-data>]]></x><y a=\"1>2\" b='<calendar-data>'/>"
                "<calendar-data a=\"x>y\"><!-- c -->A<b>ignored</b>B<?p?></calendar-data></multistatus>",
            "AignoredB\r\n", 1, 0);
    expect_text("<multistatus><calendar-data>A</c:calendar-data></calendar-data></multistatus>", "A\r\n", 1, 0);

    /* not a CalDAV answer, or not all of it */
    char *t;
    size_t n;
    CHECK_EQ(extract("<html><body>Sign in</body></html>", &t, &n, NULL), CALDAV_ERR_NOT_MULTISTATUS); free(t);
    CHECK_EQ(extract("", &t, &n, NULL), CALDAV_ERR_NOT_MULTISTATUS); free(t);
    CHECK_EQ(extract("BEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n", &t, &n, NULL), CALDAV_ERR_NOT_MULTISTATUS); free(t);
    CHECK_EQ(extract("<html><!-- never closed", &t, &n, NULL), CALDAV_ERR_NOT_MULTISTATUS); free(t);
    CHECK_EQ(extract("<multistatus><calendar-data>BEGIN:VCAL", &t, &n, NULL), CALDAV_ERR_TRUNCATED); free(t);
    CHECK_EQ(extract("<multistatus><calendar-data><![CDATA[BEGIN:VCAL", &t, &n, NULL), CALDAV_ERR_TRUNCATED); free(t);
    CHECK_EQ(extract("<multistatus><calendar-data>A</calendar-data>", &t, &n, NULL), CALDAV_ERR_TRUNCATED); free(t);
    CHECK_EQ(extract("<multistatus><calendar-data>A</calendar-data></multi", &t, &n, NULL), CALDAV_ERR_TRUNCATED); free(t);
    CHECK_EQ(extract("<multistatus><!-- cut", &t, &n, NULL), CALDAV_ERR_TRUNCATED); free(t);
    CHECK_EQ(extract("<multistatus><calendar-data a=\"", &t, &n, NULL), CALDAV_ERR_TRUNCATED); free(t);
    CHECK_EQ(caldav_extract_calendars(NULL, 0, &n, NULL), CALDAV_ERR_ARG);
    char b[] = "<multistatus/>";
    CHECK_EQ(caldav_extract_calendars(b, strlen(b), NULL, NULL), CALDAV_ERR_ARG);
}

/* ------------------------------------------------------------------ the answer, through ical */

typedef struct {
    int64_t start, end;
    bool    all_day;
    const char *summary, *location;
} want_t;

static int64_t g_now;

static void run_answer(const char *name, const char *tz, int days, const want_t *want, size_t nwant,
        unsigned blocks, unsigned in_window)
{
    size_t len;
    char *b = load_in(g_dir, name, &len);
    size_t tlen;
    caldav_extract_stats_t cs;
    CHECK_EQ(caldav_extract_calendars(b, len, &tlen, &cs), CALDAV_OK);
    CHECK_EQ(cs.blocks, blocks);
    ical_event_t out[32];
    size_t n = 0;
    ical_stats_t st;
    ical_options_t o = { .now = g_now, .window_end = g_now + (int64_t)days * 86400, .board_tz = tz };
    const ical_status_t s = ical_parse(b, tlen, &o, out, 32, &n, &st);
    CHECK_EQ(s, ICAL_OK);
    CHECK_EQ(st.in_window, in_window);
    CHECK_EQ(n, nwant);
    for (size_t i = 0; i < n && i < nwant; i++)
    {
        CHECK_EQ(out[i].start, want[i].start);
        CHECK_EQ(out[i].end, want[i].end);
        CHECK_EQ(out[i].all_day, want[i].all_day);
        CHECK_STR(out[i].summary, want[i].summary);
        CHECK_STR(out[i].location, want[i].location);
        if (out[i].start != want[i].start || strcmp(out[i].summary, want[i].summary) != 0)
            printf("  event %zu: \"%s\" at %lld, wanted \"%s\" at %lld\n", i, out[i].summary, (long long)out[i].start,
                    want[i].summary, (long long)want[i].start);
    }
    free(b);
}

static void test_fixtures(void)
{
    g_now = ut(2026, 12, 8, 10, 0);                 /* Tuesday */

    /* iCloud: CDATA, one object per event, the zone repeated in each, a series with a moved occurrence and an EXDATE in the same
     * object (the standard: a calendar object holds a UID's every component), floating, UTC, all-day, another zone, cancelled */
    const want_t icloud[] = {
        { ut(2026, 12, 9, 14, 0),   ut(2026, 12, 9, 14, 30),  false, "Call (UTC)", "" },
        { ut(2026, 12, 15, 14, 0),  ut(2026, 12, 15, 15, 0),  false, "Weekly sync (moved)", "" },   /* Tue 15:00 Paris, not Mon 10:00 */
        { ut(2026, 12, 16, 0, 0),   ut(2026, 12, 16, 2, 0),   false, "Yearly party", "" },          /* 19:00 in New York */
        { ut(2026, 12, 23, 23, 0),  ut(2026, 12, 25, 23, 0),  true,  "Holiday", "" },               /* 24 and 25 December in Paris */
        { ut(2026, 12, 24, 8, 0),   ut(2026, 12, 24, 8, 30),  false, "Monthly report", "" },        /* floating 09:00 = Paris */
        { ut(2026, 12, 28, 9, 0),   ut(2026, 12, 28, 10, 0),  false, "Weekly sync", "" },           /* 14 moved, 21 removed (EXDATE) */
    };
    run_answer("icloud_cdata.xml", PARIS, 21, icloud, 6, 6, 6);

    /* the same answer read by a board in another zone: the floating time and the all-day event follow the board, the others do not */
    {
        const want_t ny[] = {
            { ut(2026, 12, 9, 14, 0),   ut(2026, 12, 9, 14, 30),  false, "Call (UTC)", "" },
            { ut(2026, 12, 15, 14, 0),  ut(2026, 12, 15, 15, 0),  false, "Weekly sync (moved)", "" },
            { ut(2026, 12, 16, 0, 0),   ut(2026, 12, 16, 2, 0),   false, "Yearly party", "" },
            { ut(2026, 12, 24, 5, 0),   ut(2026, 12, 26, 5, 0),   true,  "Holiday", "" },
            { ut(2026, 12, 24, 14, 0),  ut(2026, 12, 24, 14, 30), false, "Monthly report", "" },
            { ut(2026, 12, 28, 9, 0),   ut(2026, 12, 28, 10, 0),  false, "Weekly sync", "" },
        };
        run_answer("icloud_cdata.xml", "EST5EDT,M3.2.0,M11.1.0", 21, ny, 6, 6, 6);
    }

    /* Nextcloud / SabreDAV: escaped text with &#13;, entities in the title and the place, folded lines, and the moved occurrence
     * of a series in ANOTHER object than the series (some servers do): the occurrence it replaces must not show twice */
    const want_t nc[] = {
        { ut(2026, 12, 9, 17, 0),   ut(2026, 12, 9, 19, 0),   false, "Choir", "" },
        { ut(2026, 12, 10, 7, 30),  ut(2026, 12, 10, 8, 15),  false, "Dentist & check-up", "Caf\xC3\xA9 <Main St>, 2nd floor" },
        { ut(2026, 12, 16, 18, 0),  ut(2026, 12, 16, 20, 0),  false, "Choir (late)", "" },
    };
    run_answer("nextcloud_escaped.xml", PARIS, 14, nc, 3, 3, 3);

    /* a server that indents; two resources that hold nothing */
    const want_t pretty[] = { { ut(2026, 12, 9, 8, 0), ut(2026, 12, 9, 8, 15), false, "Standup", "" } };
    run_answer("pretty_printed.xml", PARIS, 7, pretty, 1, 1, 1);

    /* nothing on: a valid answer, no event */
    {
        size_t len, tlen;
        char *b = load_in(g_dir, "empty_multistatus.xml", &len);
        caldav_extract_stats_t cs;
        CHECK_EQ(caldav_extract_calendars(b, len, &tlen, &cs), CALDAV_OK);
        CHECK_EQ(tlen, 0);
        CHECK_EQ(cs.blocks, 0);
        free(b);
    }

    /* the window is the one asked: the same answer, a window that stops before the moved occurrence */
    {
        size_t len, tlen;
        char *b = load_in(g_dir, "icloud_cdata.xml", &len);
        CHECK_EQ(caldav_extract_calendars(b, len, &tlen, NULL), CALDAV_OK);
        ical_event_t out[32];
        size_t n;
        ical_options_t o = { .now = g_now, .window_end = g_now + 2 * 86400, .board_tz = PARIS };
        CHECK_EQ(ical_parse(b, tlen, &o, out, 32, &n, NULL), ICAL_OK);
        CHECK_EQ(n, 1);
        CHECK_STR(out[0].summary, "Call (UTC)");
        free(b);
    }
}

/* ------------------------------------------------------------------ the same calendar through a feed and through CalDAV */

static int g_parity_cases, g_parity_objects;

static void same_events(const char *what, const ical_event_t *a, size_t na, const ical_stats_t *sa,
        const ical_event_t *b, size_t nb, const ical_stats_t *sb)
{
    bool ok = na == nb && sa->in_window == sb->in_window && sa->vevents == sb->vevents && sa->cancelled == sb->cancelled &&
        sa->recurring == sb->recurring && sa->overrides == sb->overrides && sa->invalid == sb->invalid &&
        sa->skipped_series == sb->skipped_series && sa->unknown_tzid == sb->unknown_tzid;
    for (size_t i = 0; ok && i < na; i++)
        ok = a[i].start == b[i].start && a[i].end == b[i].end && a[i].all_day == b[i].all_day &&
            strcmp(a[i].summary, b[i].summary) == 0 && strcmp(a[i].location, b[i].location) == 0;
    CHECK(ok);
    if (!ok)
    {
        printf("  %s: feed %zu event(s), CalDAV %zu\n", what, na, nb);
        for (size_t i = 0; i < na || i < nb; i++)
            printf("    %-40s | %-40s\n", i < na ? a[i].summary : "-", i < nb ? b[i].summary : "-");
    }
}

static void parity(const char *file, int64_t now, int days, const char *tz)
{
    size_t len;
    char *ics = load_in(g_ical_dir, file, &len);

    ical_event_t feed_ev[32];
    size_t feed_n = 0;
    ical_stats_t feed_st;
    ical_options_t o = { .now = now, .window_end = now + (int64_t)days * 86400, .board_tz = tz };
    char *copy = dupn(ics, &len);
    const ical_status_t fs = ical_parse(copy, len, &o, feed_ev, 32, &feed_n, &feed_st);
    free(copy);

    for (int mode = 0; mode < 2; mode++)
        for (int style = 0; style < 2; style++)
        {
            char *xml = to_multistatus(ics, mode, style);
            size_t xl, tlen;
            char *buf = dupn(xml, &xl);
            caldav_extract_stats_t cs;
            const caldav_status_t s = caldav_extract_calendars(buf, xl, &tlen, &cs);
            CHECK_EQ(s, CALDAV_OK);
            g_parity_objects += (int)cs.blocks;
            if (cs.blocks == 0)
            {
                /* a calendar with no event in it: the answer is empty, the feed gave nothing either */
                CHECK_EQ(feed_n, 0);
            }
            else
            {
                ical_event_t dav_ev[32];
                size_t dav_n = 0;
                ical_stats_t dav_st;
                const ical_status_t ds = ical_parse(buf, tlen, &o, dav_ev, 32, &dav_n, &dav_st);
                CHECK_EQ(ds, fs);
                char what[128];
                snprintf(what, sizeof(what), "%s mode %d style %d now %lld", file, mode, style, (long long)now);
                same_events(what, feed_ev, feed_n, &feed_st, dav_ev, dav_n, &dav_st);
            }
            g_parity_cases++;
            free(buf);
            free(xml);
        }
    free(ics);
}

static void test_parity(void)
{
    const int64_t NOW1 = ut(2026, 12, 6, 12, 0);
    const char *EST = "EST5EDT,M3.2.0,M11.1.0";
    /* the sets (file, now, days, zone) of the tests of the ical component, i.e. of google_calendar */
    parity("weekly_exdate.ics", NOW1, 30, PARIS);
    parity("weekly_exdate.ics", ut(2026, 12, 7, 9, 30), 1, PARIS);
    parity("weekly_exdate.ics", ut(2026, 12, 7, 10, 0), 1, PARIS);
    parity("moved_occurrence.ics", NOW1, 21, PARIS);
    parity("moved_occurrence.ics", NOW1, 21, EST);
    parity("allday_multi.ics", NOW1, 14, PARIS);
    parity("allday_multi.ics", NOW1, 1, EST);
    parity("tz_dst.ics", ut(2027, 3, 20, 12, 0), 21, PARIS);
    parity("tz_dst.ics", ut(2027, 3, 10, 12, 0), 7, PARIS);
    parity("tz_dst.ics", ut(2027, 10, 30, 12, 0), 3, PARIS);
    parity("until_count.ics", NOW1, 40, PARIS);
    parity("no_vevent.ics", NOW1, 7, PARIS);
    parity("unsupported_rules.ics", NOW1, 10, PARIS);
    parity("misc_text.ics", NOW1, 10, PARIS);
    parity("vtz_rdate.ics", ut(2026, 12, 6, 12, 0), 60, PARIS);
    parity("vtz_rdate.ics", ut(2027, 3, 1, 12, 0), 60, PARIS);
    parity("google_style.ics", NOW1, 30, PARIS);
    parity("google_style.ics", NOW1, 30, EST);
    parity("real_feed_anonymised.ics", NOW1, 90, PARIS);
    parity("real_feed_anonymised.ics", ut(2016, 3, 20, 12, 0), 14, PARIS);
    parity("real_feed_anonymised.ics", ut(2017, 4, 5, 12, 0), 15, PARIS);
    parity("real_feed_anonymised.ics", ut(2016, 3, 20, 12, 0), 14, EST);
    parity("real_feed_anonymised.ics", ut(2024, 4, 5, 6, 0), 1, PARIS);
    parity("real_feed_anonymised.ics", ut(2018, 4, 6, 12, 0), 3, PARIS);
    CHECK(g_parity_cases >= 24 * 4);
}

/* ------------------------------------------------------------------ the request */

static void test_request(void)
{
    char body[CALDAV_REPORT_BODY_MAX];
    const int64_t start = ut(2026, 12, 8, 10, 0);
    int n = caldav_report_body(body, sizeof(body), start, start + 7 * 86400);
    CHECK(n > 0 && (size_t)n == strlen(body) && n < CALDAV_REPORT_BODY_MAX);
    CHECK(strstr(body, "<c:time-range start=\"20261208T100000Z\" end=\"20261215T100000Z\"/>") != NULL);
    CHECK(strstr(body, "<c:comp-filter name=\"VCALENDAR\"><c:comp-filter name=\"VEVENT\">") != NULL);
    CHECK(strstr(body, "<d:prop><d:getetag/><c:calendar-data/></d:prop>") != NULL);
    CHECK(strncmp(body, "<?xml version=\"1.0\" encoding=\"utf-8\"?><c:calendar-query ", 56) == 0);
    CHECK(strcmp(body + n - 20, "</c:calendar-query>") == 0 || strstr(body, "</c:calendar-query>") == body + n - 19);
    /* the body is XML the extractor's own rules read as an element tree: every tag closed */
    int open = 0;
    for (const char *p = body; *p; p++)
        if (*p == '<')
        {
            if (p[1] == '/') open--;
            else if (p[1] != '?') { const char *e = strchr(p, '>'); if (e[-1] != '/') open++; }
        }
    CHECK_EQ(open, 0);
    /* 366 days, a window that crosses a year */
    n = caldav_report_body(body, sizeof(body), ut(2026, 12, 31, 23, 59), ut(2028, 1, 1, 0, 0));
    CHECK(n > 0 && strstr(body, "start=\"20261231T235900Z\" end=\"20280101T000000Z\"") != NULL);
    /* not usable */
    CHECK_EQ(caldav_report_body(body, sizeof(body), start, start), -1);
    CHECK_EQ(caldav_report_body(body, sizeof(body), start, start - 1), -1);
    CHECK_EQ(caldav_report_body(body, sizeof(body), -1, start), -1);
    CHECK_EQ(caldav_report_body(body, 100, start, start + 86400), -1);
    CHECK_EQ(caldav_report_body(NULL, 0, start, start + 86400), -1);

    char h[CALDAV_AUTH_HEADER_MAX];
    CHECK(caldav_basic_auth("Aladdin", "open sesame", h, sizeof(h)));                   /* the example of RFC 7617 */
    CHECK_STR(h, "Basic QWxhZGRpbjpvcGVuIHNlc2FtZQ==");
    CHECK(caldav_basic_auth("user", "pass", h, sizeof(h)));
    CHECK_STR(h, "Basic dXNlcjpwYXNz");
    CHECK(caldav_basic_auth("u", "", h, sizeof(h)));                                    /* "u:" : one pad group */
    CHECK_STR(h, "Basic dTo=");
    CHECK(caldav_basic_auth("ab", "c", h, sizeof(h)));                                  /* "ab:c": 4 bytes, two pads */
    CHECK_STR(h, "Basic YWI6Yw==");
    CHECK(caldav_basic_auth("abc", "de", h, sizeof(h)));                                /* 6 bytes: no pad */
    CHECK_STR(h, "Basic YWJjOmRl");
    CHECK(caldav_basic_auth("me@icloud.com", "abcd-efgh-ijkl-mnop", h, sizeof(h)));     /* an Apple app-specific password */
    CHECK_STR(h, "Basic bWVAaWNsb3VkLmNvbTphYmNkLWVmZ2gtaWprbC1tbm9w");
    CHECK(caldav_basic_auth("u", "p:with:colons", h, sizeof(h)));                       /* only the user name may not hold a ':' */
    CHECK_STR(h, "Basic dTpwOndpdGg6Y29sb25z");
    CHECK(!caldav_basic_auth("a:b", "c", h, sizeof(h)));
    CHECK(!caldav_basic_auth(NULL, "c", h, sizeof(h)));
    CHECK(!caldav_basic_auth("a", NULL, h, sizeof(h)));
    CHECK(!caldav_basic_auth("a", "c", h, 6 + 4 + 1 - 1));                              /* one byte short */
    CHECK(caldav_basic_auth("a", "c", h, 6 + 4 + 1));                                   /* exact fit */
    /* the longest account that fits the header buffer, and the first that does not (user + ':' + password = 183 bytes: 244 + 6 + 1 <= 256) */
    char user[100], pass[200];
    memset(user, 'u', 99); user[99] = '\0';
    memset(pass, 'p', 83); pass[83] = '\0';
    CHECK(caldav_basic_auth(user, pass, h, sizeof(h)) && strlen(h) == 6 + 4 * ((99 + 1 + 83 + 2) / 3));
    memset(pass, 'p', 90); pass[90] = '\0';
    CHECK(!caldav_basic_auth(user, pass, h, sizeof(h)));
    /* a buffer that is too small is not half written with a secret in it */
    char small[8];
    memset(small, 'X', sizeof(small));
    CHECK(!caldav_basic_auth("user", "pass", small, sizeof(small)));
    CHECK(small[0] == 'X');
}

/* ------------------------------------------------------------------ cut and mutated answers */

static unsigned g_seed = 12345;
static unsigned rnd(void) { g_seed = g_seed * 1103515245u + 12345u; return (g_seed >> 8) & 0xFFFFFF; }

static void feed_through(char *buf, size_t len)
{
    size_t tlen = 0;
    const caldav_status_t s = caldav_extract_calendars(buf, len, &tlen, NULL);
    if (s == CALDAV_OK)
    {
        CHECK(tlen <= len);
        if (tlen > 0)
        {
            ical_event_t out[16];
            size_t n;
            ical_options_t o = { .now = g_now, .window_end = g_now + 30 * 86400, .board_tz = PARIS };
            (void)ical_parse(buf, tlen, &o, out, 16, &n, NULL);
        }
    }
}

static void test_cut_and_mutated(void)
{
    static const char *files[] = { "icloud_cdata.xml", "nextcloud_escaped.xml", "pretty_printed.xml" };
    size_t cuts = 0, mutations = 0;
    for (size_t f = 0; f < sizeof(files) / sizeof(files[0]); f++)
    {
        size_t len;
        char *src = load_in(g_dir, files[f], &len);
        /* cut at every length: never a crash; a cut answer is never taken for a whole one (only the newline after the
         * closing tag of the root may go: the answer is whole without it) */
        const size_t whole = (size_t)(strrchr(src, '>') - src) + 1;
        for (size_t cut = 0; cut < len; cut++)
        {
            char *b = malloc(cut + 1);
            memcpy(b, src, cut);
            b[cut] = '\0';
            size_t tlen;
            const caldav_status_t s = caldav_extract_calendars(b, cut, &tlen, NULL);
            CHECK((s == CALDAV_OK) == (cut >= whole));
            free(b);
            cuts++;
        }
        /* random bytes changed */
        static const char odd[] = "<>&;\"'/]![-?#x \r\n";
        for (int i = 0; i < 1500; i++)
        {
            char *b = malloc(len + 1);
            memcpy(b, src, len + 1);
            const int k = 1 + (int)(rnd() % 4);
            for (int j = 0; j < k; j++)
                b[rnd() % len] = (rnd() % 3 == 0) ? (char)(rnd() & 0xFF) : odd[rnd() % (sizeof(odd) - 1)];
            feed_through(b, len);
            free(b);
            mutations++;
        }
        free(src);
    }
    printf("  %zu cuts, %zu mutations\n", cuts, mutations);
}

int main(int argc, char **argv)
{
    if (argc < 3)
    {
        printf("usage: test_caldav <caldav fixtures> <ical fixtures>\n");
        return 2;
    }
    g_dir = argv[1];
    g_ical_dir = argv[2];
    g_now = ut(2026, 12, 8, 10, 0);

    test_extract_units();
    test_request();
    test_fixtures();
    test_parity();
    printf("  %d feeds read both ways (%d CalDAV objects in all)\n", g_parity_cases, g_parity_objects);
    test_cut_and_mutated();

    printf("caldav: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
