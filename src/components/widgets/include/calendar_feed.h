#ifndef CALENDAR_FEED_H
#define CALENDAR_FEED_H

/* What the calendar widgets that read a feed (google_calendar, apple_calendar, later the others) decide outside LVGL and
 * outside the network, the same for all of them, so that it can be tested on the host: the settings, the address, the
 * window of time and the reading of the events, the state shown when the feed could not be read, and what is kept on the
 * screen when an update fails. No ESP-IDF call. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "ical.h"

#define CAL_FEED_DEFAULT_DAYS   7
#define CAL_FEED_MAX_DAYS       366
#define CAL_FEED_MAX_EVENTS     32
#define CAL_FEED_BODY_MAX       (2u * 1024u * 1024u)    /* a feed above this is refused, not read */

typedef enum {
    CAL_FEED_OK = 0,
    CAL_FEED_NO_CALENDAR,       /* the address is empty: nothing to fetch */
    CAL_FEED_BAD_URL,           /* not an http(s) / webcal address, or with a blank or a control character in it */
    CAL_FEED_NO_TIME,           /* the clock is not set: the window of the events cannot be placed */
    CAL_FEED_REFUSED,           /* the server answered 401, 403, 404 or 410: the address is wrong or was reset */
    CAL_FEED_UNAVAILABLE,       /* no network, a server error, a feed cut short */
    CAL_FEED_TOO_BIG,           /* more than CAL_FEED_BODY_MAX */
    CAL_FEED_NOT_A_CALENDAR,    /* the answer is not an iCalendar feed (a web page, a login form) */
    CAL_FEED_MEMORY,
} cal_feed_status_t;

#ifdef __cplusplus
extern "C" {
#endif

    /* days: 1..CAL_FEED_MAX_DAYS, else the default; max_events 1..CAL_FEED_MAX_EVENTS, else the maximum. A NULL or empty
     * string is the default. Returns true when both were usable as given. */
    bool calendar_feed_settings(const char *days, const char *max_events, int *days_out, int *max_out);

    /* The address to fetch, in a new buffer (free() it): the setting without its surrounding blanks, and webcal:// read
     * as https://. NULL, with *status set to CAL_FEED_NO_CALENDAR or CAL_FEED_BAD_URL, when there is none. */
    char *calendar_feed_url(const char *setting, cal_feed_status_t *status);

    /* What calendar_feed_url() would say, without keeping the address. */
    cal_feed_status_t calendar_feed_url_status(const char *setting);

    cal_feed_status_t calendar_feed_status_from_http(int http_status);     /* 2xx: CAL_FEED_OK */
    cal_feed_status_t calendar_feed_status_from_ical(ical_status_t s);
    const char *calendar_feed_status_text(cal_feed_status_t s);            /* what the widget shows */

    /* The events on in [now, now + days days) of a calendar held in memory, sorted, the first max_events of them (ical_parse
     * on the window every calendar widget uses), and the state to show: CAL_FEED_OK, or what ical_parse's error is
     * (calendar_feed_status_from_ical). `feed` is rewritten in place. `stats` may be NULL. */
    cal_feed_status_t calendar_feed_read(char *feed, size_t len, int64_t now, int days, const char *board_tz,
            ical_log_fn log, void *log_user, ical_event_t *out, size_t max_events, size_t *count, ical_stats_t *stats);

    /* The same over any window [from, to): the week view reads [Monday 00:00, next Monday 00:00), the past days of the week
     * included (an event that is over before `from` is not listed). */
    cal_feed_status_t calendar_feed_read_window(char *feed, size_t len, int64_t from, int64_t to, const char *board_tz,
            ical_log_fn log, void *log_user, ical_event_t *out, size_t max_events, size_t *count, ical_stats_t *stats);

    /* After an update that did not work: the events of the last good one that are still on stay on the screen. Drops the
     * ones that are over at `now` from events[0..*count) and returns NULL when some are left (draw them); else the text
     * of `status` (also when nothing was ever read: have_data false), which the widget shows instead. */
    const char *calendar_feed_failure_message(ical_event_t *events, size_t *count, bool have_data, int64_t now,
            cal_feed_status_t status);

    /* Removes the events that are over at `now` (same rule as the reader: an event with no length is over once its
     * start is past), keeps the order. Returns the new count. */
    size_t calendar_feed_drop_finished(ical_event_t *events, size_t count, int64_t now);

#ifdef __cplusplus
}
#endif

#endif
