#ifndef ICAL_H
#define ICAL_H

/* Reads a whole iCalendar feed (RFC 5545) held in memory and lists the events that are on in a window of time.
 *
 * Pure C, no ESP-IDF call, no dependence on a widget or on a provider (host tests: tests/host/run.sh). It is meant for
 * any .ics (a Google "secret address in iCal format", a published Outlook or Apple calendar, a plain file).
 *
 * What is understood (everything else is ignored, never an error):
 *   - several VEVENT, folded lines, SUMMARY, LOCATION, UID, STATUS:CANCELLED (not listed);
 *   - DTSTART, DTEND or DURATION; VALUE=DATE (all day, several days); times in UTC (Z), floating times (board zone)
 *     and TZID times: the VTIMEZONE blocks of the feed (STANDARD / DAYLIGHT, RRULE and RDATE) give the offset; a TZID
 *     with no block is read in the zone of the board;
 *   - RRULE with FREQ = DAILY, WEEKLY, MONTHLY, YEARLY, INTERVAL, COUNT, UNTIL, BYDAY (with a rank for MONTHLY and
 *     for YEARLY with BYMONTH), BYMONTHDAY, BYMONTH, BYSETPOS, WKST; RDATE; EXDATE; RECURRENCE-ID (an occurrence that
 *     was moved or changed replaces the one of the master, also when it was cancelled; RANGE=THISANDFUTURE removes
 *     the following occurrences of the master);
 *   - a rule outside that list (FREQ=HOURLY, BYWEEKNO, BYYEARDAY, BYHOUR, a rank in a WEEKLY rule, ...) is NOT
 *     expanded: the whole series is left out (counted in ical_stats_t.skipped_series, named in the log), because a
 *     partial expansion would put an event on a wrong day.
 *
 * An event that has started and not ended is listed; one that has ended is not. The window is [now, window_end).
 * Times are UTC seconds since 1970. An all-day event starts at midnight of the board zone and ends at midnight of
 * the day after its last day.
 *
 * Memory: one work area of about 20 KB from malloc(), freed before the return, plus 24 bytes per changed occurrence
 * (RECURRENCE-ID, at most 4096) and 16 bytes per EXDATE or RDATE of the event being read (at most 4096 and 1024);
 * the feed buffer is rewritten in place (lines unfolded) and is useless to the caller afterwards. The stack use is
 * small (the largest frame is checked by tests/host/run.sh): the callers run on tasks with a few KB of stack. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ICAL_SUMMARY_MAX    128     /* bytes with the terminator; a longer title is cut on a character boundary */
#define ICAL_LOCATION_MAX   96

typedef struct {
    int64_t start;                  /* UTC seconds */
    int64_t end;                    /* UTC seconds; equal to start for an event with no end and no duration */
    bool    all_day;                /* VALUE=DATE: start and end are midnights of the board zone */
    char    summary[ICAL_SUMMARY_MAX];
    char    location[ICAL_LOCATION_MAX];
} ical_event_t;

typedef enum {
    ICAL_OK = 0,
    ICAL_ERR_ARG,                   /* a NULL pointer, max_out 0, window_end <= now */
    ICAL_ERR_NOMEM,                 /* the work area could not be allocated */
    ICAL_ERR_NOT_ICAL,              /* no BEGIN:VCALENDAR (an HTML page, an error text, an empty body) */
    ICAL_ERR_TRUNCATED,             /* BEGIN:VCALENDAR without END:VCALENDAR: the events found are returned, but the
                                     * feed is incomplete (others may be missing): the caller should not trust it */
    ICAL_ERR_LIMIT,                 /* more modified occurrences (RECURRENCE-ID) than the component keeps */
} ical_status_t;

/* One line of text for the log, no title, no place, no UID, never a part of the address of the feed. */
typedef void (*ical_log_fn)(void *user, const char *msg);

typedef struct {
    int64_t     now;                /* UTC seconds */
    int64_t     window_end;         /* UTC seconds, > now */
    const char *board_tz;           /* POSIX TZ string of the board ("CET-1CEST,M3.5.0,M10.5.0/3"); NULL or "" = UTC.
                                     * Used for floating times, VALUE=DATE and a TZID the feed has no block for. */
    ical_log_fn log;                /* may be NULL */
    void       *log_user;
} ical_options_t;

typedef struct {
    uint32_t vevents;               /* VEVENT blocks read */
    uint32_t cancelled;             /* STATUS:CANCELLED, not listed */
    uint32_t recurring;             /* masters with a supported RRULE or an RDATE */
    uint32_t overrides;             /* RECURRENCE-ID blocks (kept when close to the window) */
    uint32_t invalid;               /* VEVENT with no readable DTSTART, left out */
    uint32_t skipped_series;        /* RRULE not understood: the series is left out */
    uint32_t unknown_tzid;          /* date-times whose TZID has no VTIMEZONE: read in the board zone */
    uint32_t zones;                 /* VTIMEZONE blocks read */
    uint32_t in_window;             /* occurrences on in the window (before the cut at max_out) */
    bool     complete;              /* END:VCALENDAR was seen */
} ical_stats_t;

#ifdef __cplusplus
extern "C" {
#endif

    /* feed: the whole body, MODIFIED IN PLACE; feed[len] must be writable (https_get_limited() NUL-terminates).
     * out: room for max_out events; on return the events of the window sorted by start (then end), the first
     *      max_out of them; *out_count says how many. stats may be NULL. */
    ical_status_t ical_parse(char *feed, size_t len, const ical_options_t *opt,
                             ical_event_t *out, size_t max_out, size_t *out_count, ical_stats_t *stats);

    const char *ical_status_text(ical_status_t s);

#ifdef __cplusplus
}
#endif

#endif
