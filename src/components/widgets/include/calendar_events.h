#ifndef CALENDAR_EVENTS_H
#define CALENDAR_EVENTS_H

/* The list of expanded events that the calendar widgets draw, and the cycle that fills it: the part that google_calendar
 * and apple_calendar share, so that the same calendar shows the same thing on both, in the same states. A widget only
 * says where its events come from (an .ics address, a CalDAV account): it checks its settings, gives a function that
 * fetches the body, and, when the body is not an iCalendar text yet, one that turns it into one. Everything else is here:
 *
 *   - the time to wait for (the clock must be set), the internal RAM a TLS session needs, the sizes and the timings in the
 *     log (never an address, a title or a place);
 *   - the reading of the events (ical component: recurrences, zones, moved and cancelled occurrences) over the window
 *     [now, now + days_ahead), sorted, at most max_events, the nearest ones kept;
 *   - the state when it did not work, one text per cause (calendar_feed_status_text), never "Loading..." for ever, and the
 *     events of the last good update that are still on stay on the screen;
 *   - the drawing: calendar_view.c (the list) or calendar_week.c (the week), chosen by the optional setting "view" of the widget
 *     (CAL_CFG_VIEW) and the size of its box; the week reads the window [Monday 00:00, next Monday 00:00), up to
 *     CAL_FEED_MAX_EVENTS events, and keeps what the reader counted (in_window) to say when it stopped at its cap.
 *
 * The events are in `storage`, room for CAL_FEED_MAX_EVENTS events given by the widget (in PSRAM: an event is 248 bytes).
 * All the functions that draw are called with the LVGL lock held, like the widget functions that call them. */

#include "time_format.h"
#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include "calendar_feed.h"
#include "calendar_view.h"
#include "calendar_week_layout.h"
#include "esp_err.h"
#include "misc/lv_types.h"

/* Internal RAM that must be free before a TLS session. Measured on a GT911 board, 2026-12-06: the handshake with Google takes
 * about 45 KB at its peak; free before it: 73 KB in a normal update cycle, 45 KB while the HTTP server runs. */
#define CAL_TLS_INTERNAL_MIN 56000

/* The key of the optional setting that both calendar templates have: "list" (the default, and any other value) or "week". */
#define CAL_CFG_VIEW "view"

typedef struct calendar_events_s {
    ical_event_t   *events;             /* CAL_FEED_MAX_EVENTS entries, sorted by start */
    uint8_t         count;
    bool            have_data;          /* an update succeeded since the widget was drawn (kept when the next one fails) */
    time_t          today_start;        /* local midnight of the day drawn: an event already on goes under that day */
    lv_obj_t       *content;            /* the container of calendar_view */
    widget_t       *widget;             /* the widget: its size and its settings decide the view */
    uint16_t        in_window;          /* what the reader found in the window before the cut at the cap (week view) */
    bool            for_week;           /* the events were read for the week (from Monday): the list skips the finished ones, the memory is not touched */
    uint8_t         shown;              /* the list: how many of the events it draws (the others are over) */
    uint8_t         map[CAL_FEED_MAX_EVENTS]; /* the list: the index of each event it draws */
    cal_view_t      frame;              /* the view the box is dressed for (calendar_view_set_frame) */
    const char     *message;            /* the state shown instead of the events, NULL: the events (static text) */
    time_format_t   drawn_fmt;          /* the time format of the last render: calendar_events_resize() draws again when the setting changed */
} calendar_events_t;

typedef struct {
    const char *tag;                    /* the log tag of the widget */
    const char *days;                   /* the settings as stored (text, may be NULL): days_ahead, max_events */
    const char *max_events;
    cal_feed_status_t status;           /* what the widget found in its settings: CAL_FEED_OK, CAL_FEED_NO_CALENDAR (nothing to
                                         * fetch: the widget says so), CAL_FEED_BAD_URL or CAL_FEED_MEMORY */
    bool        tls;                    /* the request is an HTTPS one: wait for the internal RAM it needs */

    /* Runs the request for the events on in [from, to) (UTC seconds: [now, now + days days) for the list, the week for the week
     * view). *body: malloc'd, NUL-ended (the cycle frees it); *http: the status; *len: its size. Return the error of the exchange as https_request_limited() does
     * (ESP_ERR_INVALID_SIZE: too big, ESP_ERR_NO_MEM). A secret it builds (a header) is wiped by it, before it returns. */
    esp_err_t (*fetch)(void *user, int64_t from, int64_t to, char **body, int *http, int *len);

    /* Optional. Turns the body into the iCalendar text the reader takes, in place: *out_len is its length (0: no event, a
     * valid answer). Returns CAL_FEED_OK or the state to show (CAL_FEED_NOT_A_CALENDAR, CAL_FEED_UNAVAILABLE...). */
    cal_feed_status_t (*unwrap)(void *user, char *body, int len, int *out_len);
    void       *user;
} calendar_source_t;

#ifdef __cplusplus
extern "C" {
#endif

    /* The widget functions of every calendar widget: draw (the frame, one line of text: "Loading..." or, with nothing to
     * fetch, the state at once), erase, move or resize. `ce` and `storage` are the widget's (static); draw clears `ce`. */
    esp_err_t calendar_events_draw(calendar_events_t *ce, ical_event_t *storage, widget_t *widget, lv_obj_t *screen,
            cal_feed_status_t initial);
    esp_err_t calendar_events_erase(widget_t *widget);
    esp_err_t calendar_events_resize(widget_t *widget);

    /* Draws the events (the list, or the week for the view the settings and the size ask for), or `message` (a state) when it is
     * not NULL. Also the redraw of what is in memory when the widget changes view or size. */
    void calendar_events_render(calendar_events_t *ce, const char *message);

    /* The whole update_data of a calendar widget: ESP_OK when the events are read and drawn (or when there is nothing to fetch),
     * ESP_FAIL when the state shown is a failure, or when the update is postponed for lack of internal RAM (nothing drawn). */
    esp_err_t calendar_events_update(calendar_events_t *ce, const calendar_source_t *src);

#ifdef __cplusplus
}
#endif

#endif
