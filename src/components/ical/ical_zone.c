/* Civil dates and time zones: the POSIX string of the board and the VTIMEZONE blocks of a feed.
 * Nothing here reads the C library's time functions or the TZ variable. */

#include "ical_priv.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ------------------------------------------------------------------ civil dates (H. Hinnant's algorithms) */

int64_t ical_floor_div(int64_t a, int64_t b)
{
    int64_t q = a / b;
    if ((a % b != 0) && (a < 0))
        q--;
    return q;
}

int64_t ical_days_from_civil(int64_t y, int m, int d)
{
    y -= m <= 2;
    const int64_t era = ical_floor_div(y, 400);
    const int64_t yoe = y - era * 400;
    const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

void ical_civil_from_days(int64_t z, int *y, int *m, int *d)
{
    z += 719468;
    const int64_t era = ical_floor_div(z, 146097);
    const int64_t doe = z - era * 146097;
    const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t yy = yoe + era * 400;
    const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int64_t mp = (5 * doy + 2) / 153;
    const int dd = (int)(doy - (153 * mp + 2) / 5 + 1);
    const int mm = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yy + (mm <= 2));
    *m = mm;
    *d = dd;
}

int ical_weekday(int64_t days)
{
    int64_t w = (days + 4) % 7;         /* 1970-01-01 was a Thursday */
    return (int)(w < 0 ? w + 7 : w);
}

int ical_days_in_month(int y, int m)
{
    static const unsigned char dim[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0))
        return 29;
    return dim[m - 1];
}

/* ------------------------------------------------------------------ POSIX TZ */

static bool parse_name(const char **p)
{
    const char *s = *p;
    if (*s == '<')
    {
        s++;
        const char *b = s;
        while (*s && *s != '>')
            s++;
        if (*s != '>' || s - b < 3 || s - b > 6)
            return false;
        *p = s + 1;
        return true;
    }
    const char *b = s;
    while (isalpha((unsigned char)*s))
        s++;
    if (s - b < 3)
        return false;
    *p = s;
    return true;
}

static bool parse_number(const char **p, int *out, int max_digits)
{
    const char *s = *p;
    int v = 0, n = 0;
    while (isdigit((unsigned char)*s) && n < max_digits)
    {
        v = v * 10 + (*s - '0');
        s++;
        n++;
    }
    if (n == 0)
        return false;
    *out = v;
    *p = s;
    return true;
}

/* [+-]hh[:mm[:ss]], in seconds, the sign as written. */
static bool parse_hms(const char **p, int *out, bool signed_ok)
{
    const char *s = *p;
    int sign = 1;
    if (signed_ok && (*s == '+' || *s == '-'))
    {
        if (*s == '-')
            sign = -1;
        s++;
    }
    int h, m = 0, sec = 0;
    if (!parse_number(&s, &h, 3))
        return false;
    if (*s == ':')
    {
        s++;
        if (!parse_number(&s, &m, 2))
            return false;
        if (*s == ':')
        {
            s++;
            if (!parse_number(&s, &sec, 2))
                return false;
        }
    }
    *out = sign * (h * 3600 + m * 60 + sec);
    *p = s;
    return true;
}

static bool parse_rule(const char **p, ical_posix_rule_t *r)
{
    const char *s = *p;
    memset(r, 0, sizeof(*r));
    r->time = 7200;
    if (*s == 'M')
    {
        s++;
        r->type = 'M';
        if (!parse_number(&s, &r->m, 2) || *s++ != '.' || !parse_number(&s, &r->w, 1) || *s++ != '.' ||
            !parse_number(&s, &r->d, 1))
            return false;
        if (r->m < 1 || r->m > 12 || r->w < 1 || r->w > 5 || r->d > 6)
            return false;
    }
    else if (*s == 'J')
    {
        s++;
        r->type = 'J';
        if (!parse_number(&s, &r->n, 3) || r->n < 1 || r->n > 365)
            return false;
    }
    else
    {
        r->type = 'N';
        if (!parse_number(&s, &r->n, 3) || r->n > 365)
            return false;
    }
    if (*s == '/')
    {
        s++;
        if (!parse_hms(&s, &r->time, true))
            return false;
    }
    *p = s;
    return true;
}

bool ical_posix_parse(const char *str, ical_posix_t *out)
{
    memset(out, 0, sizeof(*out));
    if (str == NULL || str[0] == '\0')
        return false;
    const char *s = str;
    int off;
    if (!parse_name(&s) || !parse_hms(&s, &off, true))
        return false;
    out->std_off = -off;
    out->dst_off = out->std_off;
    if (*s == '\0')
        return true;
    if (!parse_name(&s))
        return false;
    out->has_dst = true;
    out->dst_off = out->std_off + 3600;
    if (*s != ',' && *s != '\0')
    {
        if (!parse_hms(&s, &off, true))
            return false;
        out->dst_off = -off;
    }
    if (*s == '\0')
    {
        /* no rules: what the C library does, the US ones */
        const char *us_start = "M3.2.0", *us_end = "M11.1.0";
        parse_rule(&us_start, &out->start);
        parse_rule(&us_end, &out->end);
        return true;
    }
    if (*s++ != ',' || !parse_rule(&s, &out->start) || *s++ != ',' || !parse_rule(&s, &out->end))
        return false;
    return *s == '\0';
}

/* Naive seconds of the change of year y given by a rule (the time of the rule counts as written). */
static int64_t posix_rule_wall(const ical_posix_rule_t *r, int y)
{
    int64_t day;
    if (r->type == 'M')
    {
        const int64_t first = ical_days_from_civil(y, r->m, 1);
        int delta = (r->d - ical_weekday(first) + 7) % 7;
        int dom = 1 + delta + 7 * (r->w - 1);
        const int dim = ical_days_in_month(y, r->m);
        while (dom > dim)
            dom -= 7;
        day = first + dom - 1;
    }
    else if (r->type == 'J')
    {
        /* 1..365, February 29 never counted */
        int n = r->n;
        const bool leap = ical_days_in_month(y, 2) == 29;
        day = ical_days_from_civil(y, 1, 1) + n - 1;
        if (leap && n >= 60)
            day++;
    }
    else
        day = ical_days_from_civil(y, 1, 1) + r->n;
    return day * 86400 + r->time;
}

static int posix_offset_at(const ical_posix_t *p, int64_t utc)
{
    if (!p->has_dst)
        return p->std_off;
    int y, m, d;
    ical_civil_from_days(ical_floor_div(utc + p->std_off, 86400), &y, &m, &d);
    const int64_t start = posix_rule_wall(&p->start, y) - p->std_off;   /* the rule is in the time before the change */
    const int64_t end = posix_rule_wall(&p->end, y) - p->dst_off;
    bool dst;
    if (start < end)
        dst = utc >= start && utc < end;
    else
        dst = !(utc >= end && utc < start);
    return dst ? p->dst_off : p->std_off;
}

/* ------------------------------------------------------------------ VTIMEZONE */

typedef struct {
    const ical_obs_t   *o;
    const int64_t      *rdates;
    int64_t             t;
    int64_t             tod;
    int64_t             res;
} onset_scan_t;

static bool onset_cb(void *user, int64_t day)
{
    onset_scan_t *s = user;
    const int64_t wall = day * 86400 + s->tod;
    const int64_t onset = wall - s->o->off_from;
    const ical_rrule_t *r = &s->o->rule;
    if (r->until_kind == ICAL_UNTIL_UTC && onset > r->until)
        return false;
    if (r->until_kind == ICAL_UNTIL_LOCAL && wall > r->until)
        return false;
    if (r->until_kind == ICAL_UNTIL_DATE && day > r->until)
        return false;
    if (onset > s->t)
        return false;
    if (onset > s->res)
        s->res = onset;
    return true;
}

/* The latest onset of an observance that is not after t, or INT64_MIN. */
static int64_t latest_onset(const ical_zone_t *z, const ical_obs_t *o, int64_t t)
{
    int64_t res = INT64_MIN;
    const int64_t first = o->dtstart_wall - o->off_from;
    if (first <= t)
        res = first;
    for (uint16_t i = 0; i < o->rdate_count; i++)
    {
        const int64_t u = z->rdates[o->rdate_first + i] - o->off_from;
        if (u <= t && u > res)
            res = u;
    }
    if (o->has_rule && first <= t)
    {
        const int64_t dtstart_day = ical_floor_div(o->dtstart_wall, 86400);
        onset_scan_t s = { o, z->rdates, t, o->dtstart_wall - dtstart_day * 86400, res };
        /* a yearly rule has its change in the last year or two before t */
        ical_rrule_generate(&o->rule, dtstart_day, ical_floor_div(t, 86400) - 800, (int32_t *)z->scratch, 64,
                onset_cb, &s);
        res = s.res;
    }
    return res;
}

static int vtz_offset_at(const ical_zone_t *z, int64_t utc)
{
    int64_t best = INT64_MIN, earliest = INT64_MAX;
    int best_to = 0, earliest_from = 0;
    for (uint16_t i = 0; i < z->obs_count; i++)
    {
        const ical_obs_t *o = &z->obs[i];
        const int64_t first = o->dtstart_wall - o->off_from;
        if (first < earliest)
        {
            earliest = first;
            earliest_from = o->off_from;
        }
        const int64_t l = latest_onset(z, o, utc);
        if (l != INT64_MIN && l > best)
        {
            best = l;
            best_to = o->off_to;
        }
    }
    return best != INT64_MIN ? best_to : earliest_from;
}

/* ------------------------------------------------------------------ zones */

int ical_zone_offset_at(const ical_zone_t *z, int64_t utc)
{
    switch (z->kind)
    {
        case ICAL_ZONE_POSIX:   return posix_offset_at(&z->posix, utc);
        case ICAL_ZONE_VTZ:     return vtz_offset_at(z, utc);
        default:                return 0;
    }
}

int64_t ical_zone_local_to_utc(const ical_zone_t *z, int64_t wall)
{
    if (z->kind == ICAL_ZONE_UTC)
        return wall;
    if (z->kind == ICAL_ZONE_POSIX && !z->posix.has_dst)
        return wall - z->posix.std_off;

    const int oa = ical_zone_offset_at(z, wall - 86400);
    const int ob = ical_zone_offset_at(z, wall + 86400);
    if (oa == ob)
        return wall - oa;

    const int64_t ua = wall - oa, ub = wall - ob;
    const bool a_ok = ical_zone_offset_at(z, ua) == oa;
    const bool b_ok = ical_zone_offset_at(z, ub) == ob;
    if (a_ok)
        return ua;                      /* also the first of two */
    if (b_ok)
        return ub;
    return ua;                          /* does not exist: the offset before the change */
}
