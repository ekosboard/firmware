/* Host test of calendar_feed.c (the decisions of the calendar widgets that read a feed). Built by run-feed.sh. */
#include "calendar_feed.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
    CHECK(calendar_feed_settings("7", "16", &d, &m) && d == 7 && m == 16);
    CHECK(calendar_feed_settings(NULL, NULL, &d, &m) && d == 7 && m == 16);
    CHECK(calendar_feed_settings("", "", &d, &m) && d == 7 && m == 16);
    CHECK(calendar_feed_settings(" 30 ", "3", &d, &m) && d == 30 && m == 3);
    CHECK(!calendar_feed_settings("0", "16", &d, &m) && d == 7);
    CHECK(!calendar_feed_settings("-4", "16", &d, &m) && d == 7);
    CHECK(!calendar_feed_settings("abc", "16", &d, &m) && d == 7);
    CHECK(!calendar_feed_settings("5x", "16", &d, &m) && d == 7);
    CHECK(!calendar_feed_settings("367", "16", &d, &m) && d == 7);
    CHECK(calendar_feed_settings("366", "1", &d, &m) && d == 366 && m == 1);
    CHECK(!calendar_feed_settings("7", "0", &d, &m) && m == 16);
    CHECK(!calendar_feed_settings("7", "17", &d, &m) && m == 16);
    CHECK(!calendar_feed_settings("7", "99999999999999999999", &d, &m) && m == 16);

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

    printf("calendar_feed: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
