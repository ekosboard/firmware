#include "touch_wake.h"

#include <string.h>

/* ------------------------------------------------------------------------------------------------------ text */

static bool digit2(const char *s, int *out)
{
    if (s[0] < '0' || s[0] > '9' || s[1] < '0' || s[1] > '9')
        return false;
    *out = (s[0] - '0') * 10 + (s[1] - '0');
    return true;
}

/* "HH:MM", exactly 5 characters. h and m are not range-checked here. */
static bool parse_hhmm(const char *s, int *h, int *m)
{
    if (s == NULL || strlen(s) != 5 || s[2] != ':')
        return false;
    return digit2(s, h) && digit2(s + 3, m);
}

bool touch_wake_parse_start(const char *s, uint16_t *minutes)
{
    int h, m;
    if (!parse_hhmm(s, &h, &m) || h > 23 || m > 59)
        return false;
    if (minutes != NULL)
        *minutes = (uint16_t)(h * 60 + m);
    return true;
}

bool touch_wake_parse_end(const char *s, uint16_t *minutes)
{
    int h, m;
    if (!parse_hhmm(s, &h, &m))
        return false;
    int total;
    if (h == 24 && m == 0)
        total = TOUCH_WAKE_DAY_MINUTES;
    else if (h > 23 || m > 59)
        return false;
    else
        total = h * 60 + m;
    if (total == 0)         /* "00:00" is not an end: "24:00" says the end of the day */
        return false;
    if (minutes != NULL)
        *minutes = (uint16_t)total;
    return true;
}

void touch_wake_format_minutes(uint16_t minutes, char out[6])
{
    if (minutes > TOUCH_WAKE_DAY_MINUTES)
        minutes = TOUCH_WAKE_DAY_MINUTES;
    unsigned h = minutes / 60u, m = minutes % 60u;
    out[0] = (char)('0' + h / 10);
    out[1] = (char)('0' + h % 10);
    out[2] = ':';
    out[3] = (char)('0' + m / 10);
    out[4] = (char)('0' + m % 10);
    out[5] = '\0';
}

static const char *const DAY_NAMES[TOUCH_WAKE_DAY_COUNT] = { "mon", "tue", "wed", "thu", "fri", "sat", "sun" };

bool touch_wake_day_parse(const char *s, uint8_t *day)
{
    if (s == NULL)
        return false;
    for (uint8_t i = 0; i < TOUCH_WAKE_DAY_COUNT; i++)
    {
        if (strcmp(s, DAY_NAMES[i]) == 0)
        {
            if (day != NULL)
                *day = i;
            return true;
        }
    }
    return false;
}

const char *touch_wake_day_name(uint8_t day)
{
    return day < TOUCH_WAKE_DAY_COUNT ? DAY_NAMES[day] : "";
}

/* ------------------------------------------------------------------------------------------------------ rules */

void touch_wake_cfg_default(touch_wake_cfg_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
}

bool touch_wake_range_valid(const touch_wake_range_t *r)
{
    return r != NULL
        && r->start < TOUCH_WAKE_DAY_MINUTES
        && r->end >= 1 && r->end <= TOUCH_WAKE_DAY_MINUTES
        && r->start != r->end
        && (r->days & ~TOUCH_WAKE_DAYS_ALL) == 0;
}

bool touch_wake_cfg_valid(const touch_wake_cfg_t *cfg)
{
    if (cfg == NULL || cfg->count > TOUCH_WAKE_MAX_RANGES)
        return false;
    if (cfg->enabled && cfg->count == 0)
        return false;
    for (uint8_t i = 0; i < cfg->count; i++)
        if (!touch_wake_range_valid(&cfg->ranges[i]))
            return false;
    return true;
}

size_t touch_wake_blob_encode(const touch_wake_cfg_t *cfg, uint8_t *out, size_t cap)
{
    if (!touch_wake_cfg_valid(cfg) || out == NULL)
        return 0;
    size_t len = 3 + 5u * cfg->count;
    if (cap < len)
        return 0;
    out[0] = TOUCH_WAKE_BLOB_VERSION;
    out[1] = cfg->enabled ? 1 : 0;
    out[2] = cfg->count;
    for (uint8_t i = 0; i < cfg->count; i++)
    {
        uint8_t *p = out + 3 + 5u * i;
        p[0] = (uint8_t)(cfg->ranges[i].start & 0xff);
        p[1] = (uint8_t)(cfg->ranges[i].start >> 8);
        p[2] = (uint8_t)(cfg->ranges[i].end & 0xff);
        p[3] = (uint8_t)(cfg->ranges[i].end >> 8);
        p[4] = cfg->ranges[i].days;
    }
    return len;
}

bool touch_wake_blob_decode(const uint8_t *blob, size_t len, touch_wake_cfg_t *cfg)
{
    touch_wake_cfg_t tmp;
    touch_wake_cfg_default(&tmp);
    bool ok = false;

    if (blob != NULL && len >= 3 && blob[0] == TOUCH_WAKE_BLOB_VERSION && blob[1] <= 1 && blob[2] <= TOUCH_WAKE_MAX_RANGES
        && len == 3 + 5u * blob[2])
    {
        tmp.enabled = blob[1] == 1;
        tmp.count = blob[2];
        for (uint8_t i = 0; i < tmp.count; i++)
        {
            const uint8_t *p = blob + 3 + 5u * i;
            tmp.ranges[i].start = (uint16_t)(p[0] | (p[1] << 8));
            tmp.ranges[i].end = (uint16_t)(p[2] | (p[3] << 8));
            tmp.ranges[i].days = p[4];
        }
        ok = touch_wake_cfg_valid(&tmp);
    }
    if (!ok)
        touch_wake_cfg_default(&tmp);
    if (cfg != NULL)
        *cfg = tmp;
    return ok;
}

/* ------------------------------------------------------------------------------------------------------ time */

static uint8_t days_of(const touch_wake_range_t *r)
{
    return r->days != 0 ? r->days : TOUCH_WAKE_DAYS_ALL;
}

bool touch_wake_ranges_open(const touch_wake_cfg_t *cfg, time_t t)
{
    struct tm tm;
    if (cfg == NULL || cfg->count == 0 || localtime_r(&t, &tm) == NULL)
        return false;

    const int minute = tm.tm_hour * 60 + tm.tm_min;
    const int wd = (tm.tm_wday + 6) % 7;            /* tm_wday: 0 = sunday; here 0 = monday */
    const int prev = (wd + 6) % 7;

    for (uint8_t i = 0; i < cfg->count && i < TOUCH_WAKE_MAX_RANGES; i++)
    {
        const touch_wake_range_t *r = &cfg->ranges[i];
        if (!touch_wake_range_valid(r))             /* never happens with a stored or posted setting: a range that means nothing is not open */
            continue;
        const uint8_t days = days_of(r);
        if (r->start < r->end)
        {
            if (((days >> wd) & 1) && minute >= r->start && minute < r->end)
                return true;
        }
        else
        {
            if (((days >> wd) & 1) && minute >= r->start)           /* the evening of the day it starts */
                return true;
            if (((days >> prev) & 1) && minute < r->end)            /* the morning after */
                return true;
        }
    }
    return false;
}

/* The instant of `minutes` since midnight, `day_offset` days after the day of `base` (local time, mktime() normalises). */
static time_t local_instant(const struct tm *base, int day_offset, int minutes)
{
    struct tm tm = *base;
    tm.tm_mday += day_offset;
    tm.tm_hour = minutes / 60;
    tm.tm_min = minutes % 60;
    tm.tm_sec = 0;
    tm.tm_isdst = -1;
    return mktime(&tm);
}

bool touch_wake_next_change(const touch_wake_cfg_t *cfg, time_t now, time_t *when)
{
    struct tm base;
    if (cfg == NULL || cfg->count == 0 || localtime_r(&now, &base) == NULL)
        return false;

    const bool state_now = touch_wake_ranges_open(cfg, now);
    const int base_wd = (base.tm_wday + 6) % 7;
    bool found = false;
    time_t best = 0;

    /* Start days from yesterday (a range that passes midnight ends today) to a week ahead (the pattern repeats every 7 days).
     * Between two boundaries the state is constant, so the first boundary whose state is not the state now is the first change. */
    for (int d = -1; d <= 7; d++)
    {
        const int wd = ((base_wd + d) % 7 + 7) % 7;
        for (uint8_t i = 0; i < cfg->count && i < TOUCH_WAKE_MAX_RANGES; i++)
        {
            const touch_wake_range_t *r = &cfg->ranges[i];
            if (!touch_wake_range_valid(r) || !((days_of(r) >> wd) & 1))
                continue;
            const time_t cand[2] = {
                local_instant(&base, d, r->start),
                (r->end > r->start) ? local_instant(&base, d, r->end) : local_instant(&base, d + 1, r->end),
            };
            for (int k = 0; k < 2; k++)
            {
                const time_t c = cand[k];
                if (c == (time_t)-1 || c <= now || (found && c >= best))
                    continue;
                if (touch_wake_ranges_open(cfg, c) != state_now)
                {
                    best = c;
                    found = true;
                }
            }
        }
    }
    if (found && when != NULL)
        *when = best;
    return found;
}

/* ------------------------------------------------------------------------------------------------------ decision */

void touch_wake_decide(const touch_wake_cfg_t *cfg, const touch_wake_env_t *env, time_t now, touch_wake_decision_t *out)
{
    memset(out, 0, sizeof(*out));
    out->reason = TOUCH_WAKE_REASON_NONE;
    if (cfg == NULL || env == NULL || !cfg->enabled || !env->available)
        return;

    if (!env->time_valid)
        out->reason = TOUCH_WAKE_REASON_NO_TIME;
    else if (!env->touch_ok)
        out->reason = TOUCH_WAKE_REASON_TOUCH_ERROR;
    else if (!env->battery_ok)
        out->reason = TOUCH_WAKE_REASON_BATTERY;
    else if (!touch_wake_ranges_open(cfg, now))
        out->reason = TOUCH_WAKE_REASON_OUTSIDE_RANGE;
    else
        out->active = true;
}

const char *touch_wake_reason_str(touch_wake_reason_t reason)
{
    switch (reason)
    {
        case TOUCH_WAKE_REASON_OUTSIDE_RANGE:   return "outside_range";
        case TOUCH_WAKE_REASON_NO_TIME:         return "no_time";
        case TOUCH_WAKE_REASON_BATTERY:         return "battery";
        case TOUCH_WAKE_REASON_TOUCH_ERROR:     return "touch_error";
        default:                                return "";
    }
}
