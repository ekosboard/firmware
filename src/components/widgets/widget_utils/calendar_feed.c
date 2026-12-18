#include "calendar_feed.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static bool parse_int_in(const char *s, int lo, int hi, int *out)
{
    if (s == NULL)
        return false;
    while (isspace((unsigned char)*s))
        s++;
    if (*s == '\0')
        return false;
    char *end;
    long v = strtol(s, &end, 10);
    while (isspace((unsigned char)*end))
        end++;
    if (*end != '\0' || v < lo || v > hi)
        return false;
    *out = (int)v;
    return true;
}

bool calendar_feed_settings(const char *days, const char *max_events, int *days_out, int *max_out)
{
    bool ok = true;
    if (!parse_int_in(days, 1, CAL_FEED_MAX_DAYS, days_out))
    {
        *days_out = CAL_FEED_DEFAULT_DAYS;
        ok = (days == NULL || days[0] == '\0');
    }
    if (!parse_int_in(max_events, 1, CAL_FEED_MAX_EVENTS, max_out))
    {
        *max_out = CAL_FEED_MAX_EVENTS;
        ok = ok && (max_events == NULL || max_events[0] == '\0');
    }
    return ok;
}

char *calendar_feed_url(const char *setting, cal_feed_status_t *status)
{
    *status = CAL_FEED_NO_CALENDAR;
    if (setting == NULL)
        return NULL;
    while (isspace((unsigned char)*setting))
        setting++;
    size_t n = strlen(setting);
    while (n > 0 && isspace((unsigned char)setting[n - 1]))
        n--;
    if (n == 0)
        return NULL;

    *status = CAL_FEED_BAD_URL;
    for (size_t i = 0; i < n; i++)
        if ((unsigned char)setting[i] <= ' ' || (unsigned char)setting[i] == 0x7f)
            return NULL;

    /* http is kept as it is (the feed of a calendar server on the local network may have no TLS); webcal is https */
    static const struct { const char *prefix; const char *scheme; } schemes[] = {
        { "https://", "https://" }, { "http://", "http://" }, { "webcals://", "https://" }, { "webcal://", "https://" },
    };
    for (size_t k = 0; k < sizeof(schemes) / sizeof(schemes[0]); k++)
    {
        const size_t pn = strlen(schemes[k].prefix);
        if (n <= pn || strncasecmp(setting, schemes[k].prefix, pn) != 0)
            continue;
        const size_t sn = strlen(schemes[k].scheme);
        char *url = malloc(sn + (n - pn) + 1);
        if (url == NULL)
        {
            *status = CAL_FEED_MEMORY;
            return NULL;
        }
        memcpy(url, schemes[k].scheme, sn);
        memcpy(url + sn, setting + pn, n - pn);
        url[sn + (n - pn)] = '\0';
        *status = CAL_FEED_OK;
        return url;
    }
    return NULL;
}

cal_feed_status_t calendar_feed_url_status(const char *setting)
{
    cal_feed_status_t st;
    char *url = calendar_feed_url(setting, &st);
    if (url != NULL)
    {
        memset(url, 0, strlen(url));    /* the address is a secret */
        free(url);
    }
    return st;
}

cal_feed_status_t calendar_feed_status_from_http(int http)
{
    if (http >= 200 && http < 300)
        return CAL_FEED_OK;
    if (http == 401 || http == 403 || http == 404 || http == 410)
        return CAL_FEED_REFUSED;
    return CAL_FEED_UNAVAILABLE;
}

cal_feed_status_t calendar_feed_status_from_ical(ical_status_t s)
{
    switch (s)
    {
        case ICAL_OK:               return CAL_FEED_OK;
        case ICAL_ERR_NOT_ICAL:     return CAL_FEED_NOT_A_CALENDAR;
        case ICAL_ERR_NOMEM:        return CAL_FEED_MEMORY;
        default:                    return CAL_FEED_UNAVAILABLE;       /* cut short, too many changes, bad arguments */
    }
}

const char *calendar_feed_status_text(cal_feed_status_t s)
{
    switch (s)
    {
        case CAL_FEED_OK:               return "";
        case CAL_FEED_NO_CALENDAR:      return "No calendar set";
        case CAL_FEED_BAD_URL:          return "Check the calendar address";
        case CAL_FEED_NO_TIME:          return "Time not synced";
        case CAL_FEED_REFUSED:          return "Check the calendar address";
        case CAL_FEED_TOO_BIG:          return "Calendar too big";
        case CAL_FEED_NOT_A_CALENDAR:   return "Not a calendar feed";
        case CAL_FEED_MEMORY:
        case CAL_FEED_UNAVAILABLE:
        default:                        return "Calendar unavailable";
    }
}

size_t calendar_feed_drop_finished(ical_event_t *events, size_t count, int64_t now)
{
    size_t w = 0;
    for (size_t i = 0; i < count; i++)
    {
        const bool over = events[i].end > events[i].start ? events[i].end <= now : events[i].start < now;
        if (over)
            continue;
        if (w != i)
            events[w] = events[i];
        w++;
    }
    return w;
}

cal_feed_status_t calendar_feed_read_window(char *feed, size_t len, int64_t from, int64_t to, const char *board_tz,
        ical_log_fn log, void *log_user, ical_event_t *out, size_t max_events, size_t *count, ical_stats_t *stats)
{
    const ical_options_t opt = {
        .now = from,
        .window_end = to,
        .board_tz = board_tz,
        .log = log,
        .log_user = log_user,
    };
    return calendar_feed_status_from_ical(ical_parse(feed, len, &opt, out, max_events, count, stats));
}

cal_feed_status_t calendar_feed_read(char *feed, size_t len, int64_t now, int days, const char *board_tz,
        ical_log_fn log, void *log_user, ical_event_t *out, size_t max_events, size_t *count, ical_stats_t *stats)
{
    return calendar_feed_read_window(feed, len, now, now + (int64_t)days * 86400, board_tz, log, log_user, out, max_events,
            count, stats);
}

const char *calendar_feed_failure_message(ical_event_t *events, size_t *count, bool have_data, int64_t now,
        cal_feed_status_t status)
{
    if (have_data)
    {
        *count = calendar_feed_drop_finished(events, *count, now);
        if (*count > 0)
            return NULL;
    }
    return calendar_feed_status_text(status);
}
