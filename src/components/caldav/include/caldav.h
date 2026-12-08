#ifndef CALDAV_H
#define CALDAV_H

/* What the CalDAV widgets need, in plain C with no ESP-IDF call (host tests: components/caldav/tests/host/run.sh):
 * the request of a time-range query, the Basic header, and the reading of the answer (a WebDAV multistatus) down to
 * ONE iCalendar text that the ical component reads. The network is the widget's (https_request_limited). */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ------------------------------------------------------------------ the request */

#define CALDAV_REPORT_BODY_MAX      512     /* room caldav_report_body() needs */
#define CALDAV_AUTH_HEADER_MAX      256     /* room caldav_basic_auth() needs: "Basic " + base64(user:password) */

/* The body of a calendar-query REPORT (RFC 4791 7.8, 9.9): the events that have an instance on in
 * [start, end), as UTC seconds. The server expands the recurrences itself to decide, and returns each whole calendar
 * object (a series with its modified occurrences) ONCE, not the occurrences: the board expands them (ical component).
 * Returns the length, or -1 when it does not fit or the times are not usable. */
int caldav_report_body(char *out, size_t size, int64_t start, int64_t end);

/* "Basic base64(user:password)". false when it does not fit, or when the user name has a ':' (the scheme could not
 * tell where it stops). Neither is logged: the caller wipes `out` once the request is made. */
bool caldav_basic_auth(const char *user, const char *password, char *out, size_t size);

/* ------------------------------------------------------------------ the answer */

typedef enum {
    CALDAV_OK = 0,
    CALDAV_ERR_ARG,
    CALDAV_ERR_NOT_MULTISTATUS,     /* no <multistatus> element: not an answer of a CalDAV server (a web page, a login form) */
    CALDAV_ERR_TRUNCATED,           /* the XML stops inside an element: the body is incomplete, others may be missing */
} caldav_status_t;

typedef struct {
    uint32_t blocks;                /* <calendar-data> that held a text (one calendar object each) */
    uint32_t empty;                 /* <calendar-data> with nothing in it (a resource the server could not give) */
} caldav_extract_stats_t;

/* Replaces the XML in `xml` (len bytes, xml[len] writable) by the iCalendar texts of all its <calendar-data> elements,
 * one after the other, each ended by CRLF, NUL-ended; *out_len is the length of that text (0: no event in the answer,
 * a valid answer). The text is decoded as the XML says (CDATA, &lt; &gt; &amp; &quot; &apos;, &#13; &#xD;, numeric
 * references to any character); the decoding never grows the text, so it is done in place: no allocation, and no limit
 * on the number of events other than the size of the body. `stats` may be NULL.
 *
 * The blocks are NOT merged: each keeps its own VCALENDAR, VTIMEZONE and VEVENTs. ical_parse() reads the whole text
 * as one feed, so a series and its modified occurrences that a server gave in two objects are still put together by
 * UID, and a zone declared once serves the events of all the blocks.
 *
 * Elements are found by local name (the prefix is whatever the server chose: <C:calendar-data>, <cal:calendar-data>,
 * <calendar-data xmlns=...>). On an error `xml` is left in an undefined state. */
caldav_status_t caldav_extract_calendars(char *xml, size_t len, size_t *out_len, caldav_extract_stats_t *stats);

const char *caldav_status_text(caldav_status_t s);

#endif /* CALDAV_H */
