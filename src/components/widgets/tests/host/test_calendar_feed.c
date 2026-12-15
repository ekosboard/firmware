/* Host test of calendar_feed.c (the decisions of the calendar widgets that read a feed). Built by run-feed.sh. */
#include "calendar_feed.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int checks, failed;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void url_case(const char *in, cal_feed_status_t want, const char *want_url)
{
    cal_feed_status_t st;
    char *u = calendar_feed_url(in, &st);
    checks++;
    if (st != want || (want_url ? (u == NULL || strcmp(u, want_url) != 0) : u != NULL))
    {
        failed++;
        printf("FAIL url \"%s\": status %d (want %d), url %s\n", in ? in : "(null)", st, want, u ? u : "(null)");
    }
    free(u);
}

int main(void)
{
    int d, m;
    char top[16], over[16];
    snprintf(top, sizeof top, "%d", CAL_FEED_MAX_EVENTS);
    snprintf(over, sizeof over, "%d", CAL_FEED_MAX_EVENTS + 1);
    CHECK(calendar_feed_settings("7", "16", &d, &m) && d == 7 && m == 16);
    CHECK(calendar_feed_settings("7", top, &d, &m) && d == 7 && m == CAL_FEED_MAX_EVENTS);
    CHECK(calendar_feed_settings(NULL, NULL, &d, &m) && d == 7 && m == CAL_FEED_MAX_EVENTS);
    CHECK(calendar_feed_settings("", "", &d, &m) && d == 7 && m == CAL_FEED_MAX_EVENTS);
    CHECK(calendar_feed_settings(" 30 ", "3", &d, &m) && d == 30 && m == 3);
    CHECK(!calendar_feed_settings("0", "16", &d, &m) && d == 7);
    CHECK(!calendar_feed_settings("-4", "16", &d, &m) && d == 7);
    CHECK(!calendar_feed_settings("abc", "16", &d, &m) && d == 7);
    CHECK(!calendar_feed_settings("5x", "16", &d, &m) && d == 7);
    CHECK(!calendar_feed_settings("367", "16", &d, &m) && d == 7);
    CHECK(calendar_feed_settings("366", "1", &d, &m) && d == 366 && m == 1);
    CHECK(!calendar_feed_settings("7", "0", &d, &m) && m == CAL_FEED_MAX_EVENTS);
    CHECK(!calendar_feed_settings("7", over, &d, &m) && m == CAL_FEED_MAX_EVENTS);
    CHECK(!calendar_feed_settings("7", "99999999999999999999", &d, &m) && m == CAL_FEED_MAX_EVENTS);

    url_case(NULL, CAL_FEED_NO_CALENDAR, NULL);
    url_case("", CAL_FEED_NO_CALENDAR, NULL);
    url_case("   \t ", CAL_FEED_NO_CALENDAR, NULL);
    url_case("https://example.invalid/cal/basic.ics", CAL_FEED_OK, "https://example.invalid/cal/basic.ics");
    url_case("  https://example.invalid/cal/basic.ics\n", CAL_FEED_OK, "https://example.invalid/cal/basic.ics");
    url_case("HTTPS://example.invalid/x", CAL_FEED_OK, "https://example.invalid/x");
    url_case("http://192.168.1.5/cal.ics", CAL_FEED_OK, "http://192.168.1.5/cal.ics");
    url_case("webcal://example.invalid/x.ics", CAL_FEED_OK, "https://example.invalid/x.ics");
    url_case("webcals://example.invalid/x.ics", CAL_FEED_OK, "https://example.invalid/x.ics");
    url_case("ftp://example.invalid/x.ics", CAL_FEED_BAD_URL, NULL);
    url_case("example.invalid/x.ics", CAL_FEED_BAD_URL, NULL);
    url_case("https://", CAL_FEED_BAD_URL, NULL);
    url_case("https://exa mple.invalid/x", CAL_FEED_BAD_URL, NULL);
    url_case("https://example.invalid/x\r\nHost: evil", CAL_FEED_BAD_URL, NULL);

    CHECK(calendar_feed_url_status(NULL) == CAL_FEED_NO_CALENDAR);
    CHECK(calendar_feed_url_status("https://example.invalid/a.ics") == CAL_FEED_OK);
    CHECK(calendar_feed_url_status("not an address") == CAL_FEED_BAD_URL);

    CHECK(calendar_feed_status_from_http(200) == CAL_FEED_OK);
    CHECK(calendar_feed_status_from_http(204) == CAL_FEED_OK);
    CHECK(calendar_feed_status_from_http(404) == CAL_FEED_REFUSED);
    CHECK(calendar_feed_status_from_http(403) == CAL_FEED_REFUSED);
    CHECK(calendar_feed_status_from_http(401) == CAL_FEED_REFUSED);
    CHECK(calendar_feed_status_from_http(500) == CAL_FEED_UNAVAILABLE);
    CHECK(calendar_feed_status_from_http(429) == CAL_FEED_UNAVAILABLE);
    CHECK(calendar_feed_status_from_http(-1) == CAL_FEED_UNAVAILABLE);
    CHECK(calendar_feed_status_from_ical(ICAL_OK) == CAL_FEED_OK);
    CHECK(calendar_feed_status_from_ical(ICAL_ERR_NOT_ICAL) == CAL_FEED_NOT_A_CALENDAR);
    CHECK(calendar_feed_status_from_ical(ICAL_ERR_TRUNCATED) == CAL_FEED_UNAVAILABLE);
    CHECK(calendar_feed_status_from_ical(ICAL_ERR_NOMEM) == CAL_FEED_MEMORY);

    /* no state is an empty text, none stays on "Loading..." */
    for (int s = CAL_FEED_NO_CALENDAR; s <= CAL_FEED_MEMORY; s++)
        CHECK(calendar_feed_status_text((cal_feed_status_t)s)[0] != '\0' && strcmp(calendar_feed_status_text((cal_feed_status_t)s), "Loading...") != 0);
    CHECK(strcmp(calendar_feed_status_text(CAL_FEED_NO_CALENDAR), "No calendar set") == 0);
    CHECK(strcmp(calendar_feed_status_text(CAL_FEED_UNAVAILABLE), "Calendar unavailable") == 0);

    ical_event_t ev[5];
    memset(ev, 0, sizeof(ev));
    ev[0].start = 100; ev[0].end = 200; strcpy(ev[0].summary, "over");
    ev[1].start = 150; ev[1].end = 400; strcpy(ev[1].summary, "on");
    ev[2].start = 300; ev[2].end = 300; strcpy(ev[2].summary, "instant later");
    ev[3].start = 250; ev[3].end = 250; strcpy(ev[3].summary, "instant over");
    ev[4].start = 500; ev[4].end = 600; strcpy(ev[4].summary, "later");
    size_t n = calendar_feed_drop_finished(ev, 5, 260);
    CHECK(n == 3);
    CHECK(strcmp(ev[0].summary, "on") == 0 && strcmp(ev[1].summary, "instant later") == 0 && strcmp(ev[2].summary, "later") == 0);
    CHECK(calendar_feed_drop_finished(ev, 3, 1000) == 0);
    CHECK(calendar_feed_drop_finished(ev, 0, 1000) == 0);

    /* the window and the reading: the same for every calendar widget */
    {
        static const char feed[] =
            "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n"
            "BEGIN:VEVENT\r\nUID:a@x\r\nDTSTART:20261210T100000Z\r\nDTEND:20261210T110000Z\r\nSUMMARY:Inside\r\nEND:VEVENT\r\n"
            "BEGIN:VEVENT\r\nUID:b@x\r\nDTSTART:20261225T100000Z\r\nDTEND:20261225T110000Z\r\nSUMMARY:After the window\r\nEND:VEVENT\r\n"
            "BEGIN:VEVENT\r\nUID:c@x\r\nDTSTART:20261201T100000Z\r\nDTEND:20261201T110000Z\r\nSUMMARY:Before\r\nEND:VEVENT\r\n"
            "END:VCALENDAR\r\n";
        const int64_t now = 1796724000;                 /* 2026-12-08 10:00:00 UTC */
        char *buf = strdup(feed);
        ical_event_t out[4];
        size_t n = 99;
        ical_stats_t st;
        CHECK(calendar_feed_read(buf, strlen(buf), now, 7, "CET-1CEST,M3.5.0,M10.5.0/3", NULL, NULL, out, 4, &n, &st) == CAL_FEED_OK);
        CHECK(n == 1 && strcmp(out[0].summary, "Inside") == 0 && st.in_window == 1 && st.complete);
        free(buf);
        buf = strdup(feed);
        CHECK(calendar_feed_read(buf, strlen(buf), now, 30, NULL, NULL, NULL, out, 4, &n, NULL) == CAL_FEED_OK && n == 2);
        CHECK(strcmp(out[0].summary, "Inside") == 0 && strcmp(out[1].summary, "After the window") == 0);   /* sorted */
        free(buf);
        buf = strdup(feed);
        CHECK(calendar_feed_read(buf, strlen(buf), now, 30, NULL, NULL, NULL, out, 1, &n, &st) == CAL_FEED_OK && n == 1);
        CHECK(strcmp(out[0].summary, "Inside") == 0 && st.in_window == 2);  /* the nearest are kept, the farthest cut */
        free(buf);
        char html[] = "<html><body>Sign in</body></html>";
        CHECK(calendar_feed_read(html, strlen(html), now, 7, NULL, NULL, NULL, out, 4, &n, NULL) == CAL_FEED_NOT_A_CALENDAR && n == 0);
        char cut[] = "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:a@x\r\nDTSTART:20261210T100000Z\r\n";
        CHECK(calendar_feed_read(cut, strlen(cut), now, 7, NULL, NULL, NULL, out, 4, &n, NULL) == CAL_FEED_UNAVAILABLE);
    }

    /* the week window: the days of the week that are already past are read, an event that is over before the window is not */
    {
        const char week_feed[] =
            "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n"
            "BEGIN:VEVENT\r\nUID:a@x\r\nSUMMARY:Monday\r\nDTSTART:20261130T090000Z\r\nDTEND:20261130T100000Z\r\nEND:VEVENT\r\n"
            "BEGIN:VEVENT\r\nUID:b@x\r\nSUMMARY:Sunday late\r\nDTSTART:20261206T220000Z\r\nDTEND:20261206T230000Z\r\nEND:VEVENT\r\n"
            "BEGIN:VEVENT\r\nUID:c@x\r\nSUMMARY:Before\r\nDTSTART:20261129T090000Z\r\nDTEND:20261129T100000Z\r\nEND:VEVENT\r\n"
            "BEGIN:VEVENT\r\nUID:d@x\r\nSUMMARY:Next week\r\nDTSTART:20261207T090000Z\r\nDTEND:20261207T100000Z\r\nEND:VEVENT\r\n"
            "END:VCALENDAR\r\n";
        ical_event_t out[8];
        size_t n = 0;
        ical_stats_t st;
        char *buf = strdup(week_feed);
        /* Monday 30 November 2026 00:00 UTC and the next Monday: UTC board, no zone */
        struct tm t = { .tm_year = 2026 - 1900, .tm_mon = 10, .tm_mday = 30 };
        const int64_t from_utc = (int64_t)timegm(&t);
        CHECK(calendar_feed_read_window(buf, strlen(buf), from_utc, from_utc + 7 * 86400, NULL, NULL, NULL, out, 8, &n, &st) == CAL_FEED_OK);
        CHECK(n == 2 && strcmp(out[0].summary, "Monday") == 0 && strcmp(out[1].summary, "Sunday late") == 0 && st.in_window == 2);
        free(buf);
        buf = strdup(week_feed);
        CHECK(calendar_feed_read_window(buf, strlen(buf), from_utc, from_utc + 7 * 86400, NULL, NULL, NULL, out, 1, &n, &st) == CAL_FEED_OK);
        CHECK(n == 1 && st.in_window == 2);                   /* the cap: what was cut is counted */
        free(buf);
        buf = strdup(week_feed);                              /* the old call is the same call: [now, now + days) */
        CHECK(calendar_feed_read(buf, strlen(buf), from_utc, 7, NULL, NULL, NULL, out, 8, &n, NULL) == CAL_FEED_OK && n == 2);
        free(buf);
    }

    /* what an update that failed leaves on the screen */
    {
        ical_event_t e[3];
        memset(e, 0, sizeof(e));
        e[0].start = 100; e[0].end = 200; strcpy(e[0].summary, "over");
        e[1].start = 150; e[1].end = 400; strcpy(e[1].summary, "on");
        e[2].start = 500; e[2].end = 600; strcpy(e[2].summary, "later");
        size_t k = 3;
        CHECK(calendar_feed_failure_message(e, &k, true, 260, CAL_FEED_UNAVAILABLE) == NULL && k == 2);   /* the old events stay */
        CHECK(strcmp(e[0].summary, "on") == 0);
        k = 2;
        const char *m = calendar_feed_failure_message(e, &k, true, 1000, CAL_FEED_UNAVAILABLE);          /* all over: the state */
        CHECK(m != NULL && strcmp(m, "Calendar unavailable") == 0 && k == 0);
        k = 2;
        m = calendar_feed_failure_message(e, &k, false, 260, CAL_FEED_REFUSED);                          /* never read: the state */
        CHECK(m != NULL && strcmp(m, "Check the calendar address") == 0);
        for (int s = CAL_FEED_NO_CALENDAR; s <= CAL_FEED_MEMORY; s++)
        {
            k = 0;
            m = calendar_feed_failure_message(e, &k, false, 0, (cal_feed_status_t)s);
            CHECK(m != NULL && m[0] != '\0' && strcmp(m, "Loading...") != 0);
        }
    }

    printf("calendar_feed: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
