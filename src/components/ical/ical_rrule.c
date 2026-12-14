/* RRULE (RFC 5545 3.3.10): the part of it the component expands, and the generator of the days of a series.
 * The generator works on dates only (days since 1970); the time of day and the zone are the caller's. */

#include "ical_priv.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ------------------------------------------------------------------ parsing */

static bool name_is(const char *s, size_t n, const char *name)
{
    return strlen(name) == n && strncasecmp(s, name, n) == 0;
}

/* [+-]digits, whole token. */
static bool parse_int(const char *s, size_t n, int *out, int lo, int hi)
{
    size_t i = 0;
    int sign = 1;
    if (n > 0 && (s[0] == '+' || s[0] == '-'))
    {
        sign = s[0] == '-' ? -1 : 1;
        i = 1;
    }
    if (i >= n || n - i > 6)
        return false;
    long v = 0;
    for (; i < n; i++)
    {
        if (!isdigit((unsigned char)s[i]))
            return false;
        v = v * 10 + (s[i] - '0');
    }
    v *= sign;
    if (v < lo || v > hi)
        return false;
    *out = (int)v;
    return true;
}

static int weekday_code(const char *s)
{
    static const char *const names[7] = { "SU", "MO", "TU", "WE", "TH", "FR", "SA" };
    for (int i = 0; i < 7; i++)
        if (strncasecmp(s, names[i], 2) == 0)
            return i;
    return -1;
}

static bool parse_digits(const char *s, int n, int *out)
{
    int v = 0;
    for (int i = 0; i < n; i++)
    {
        if (!isdigit((unsigned char)s[i]))
            return false;
        v = v * 10 + (s[i] - '0');
    }
    *out = v;
    return true;
}

static bool parse_until(const char *s, size_t n, ical_rrule_t *r)
{
    int y, mo, d, h = 0, mi = 0, se = 0;
    if (n < 8 || !parse_digits(s, 4, &y) || !parse_digits(s + 4, 2, &mo) || !parse_digits(s + 6, 2, &d))
        return false;
    if (mo < 1 || mo > 12 || d < 1 || d > ical_days_in_month(y, mo))
        return false;
    const int64_t day = ical_days_from_civil(y, mo, d);
    if (n == 8)
    {
        r->until_kind = ICAL_UNTIL_DATE;
        r->until = day;
        return true;
    }
    if ((n != 15 && n != 16) || s[8] != 'T' || !parse_digits(s + 9, 2, &h) || !parse_digits(s + 11, 2, &mi) ||
        !parse_digits(s + 13, 2, &se) || h > 23 || mi > 59 || se > 60)
        return false;
    if (n == 16 && s[15] != 'Z')
        return false;
    r->until = day * 86400 + h * 3600 + mi * 60 + (se > 59 ? 59 : se);
    r->until_kind = (n == 16) ? ICAL_UNTIL_UTC : ICAL_UNTIL_LOCAL;
    return true;
}

ical_rr_status_t ical_rrule_parse(const char *text, size_t len, ical_rrule_t *r, const char **reason)
{
    const char *why = "";
    memset(r, 0, sizeof(*r));
    r->interval = 1;
    r->wkst = 1;
    const char *p = text, *end = text + len;
    bool unsupported = false;

    while (p < end)
    {
        const char *semi = memchr(p, ';', (size_t)(end - p));
        const char *part_end = semi ? semi : end;
        const char *eq = memchr(p, '=', (size_t)(part_end - p));
        if (p == part_end)
        {
            p = part_end + 1;
            continue;
        }
        if (eq == NULL)
        {
            *reason = "rule part without a value";
            return ICAL_RR_INVALID;
        }
        const char *name = p, *val = eq + 1;
        const size_t nn = (size_t)(eq - p), vn = (size_t)(part_end - val);

        if (name_is(name, nn, "FREQ"))
        {
            if (vn == 5 && strncasecmp(val, "DAILY", 5) == 0) r->freq = ICAL_FREQ_DAILY;
            else if (vn == 6 && strncasecmp(val, "WEEKLY", 6) == 0) r->freq = ICAL_FREQ_WEEKLY;
            else if (vn == 7 && strncasecmp(val, "MONTHLY", 7) == 0) r->freq = ICAL_FREQ_MONTHLY;
            else if (vn == 6 && strncasecmp(val, "YEARLY", 6) == 0) r->freq = ICAL_FREQ_YEARLY;
            else
            {
                unsupported = true;
                why = "FREQ other than DAILY, WEEKLY, MONTHLY, YEARLY";
            }
        }
        else if (name_is(name, nn, "INTERVAL"))
        {
            int v;
            if (!parse_int(val, vn, &v, 1, 10000))
            {
                *reason = "bad INTERVAL";
                return ICAL_RR_INVALID;
            }
            r->interval = (uint16_t)v;
        }
        else if (name_is(name, nn, "COUNT"))
        {
            int v;
            if (!parse_int(val, vn, &v, 1, 1000000))
            {
                *reason = "bad COUNT";
                return ICAL_RR_INVALID;
            }
            r->count = v;
        }
        else if (name_is(name, nn, "UNTIL"))
        {
            if (!parse_until(val, vn, r))
            {
                *reason = "bad UNTIL";
                return ICAL_RR_INVALID;
            }
        }
        else if (name_is(name, nn, "WKST"))
        {
            int wd = (vn == 2) ? weekday_code(val) : -1;
            if (wd < 0)
            {
                *reason = "bad WKST";
                return ICAL_RR_INVALID;
            }
            r->wkst = (uint8_t)wd;
        }
        else if (name_is(name, nn, "BYDAY"))
        {
            const char *q = val;
            while (q < part_end)
            {
                const char *comma = memchr(q, ',', (size_t)(part_end - q));
                const char *e = comma ? comma : part_end;
                size_t n = (size_t)(e - q);
                if (n < 2 || r->nbyday >= ICAL_BYDAY_MAX)
                {
                    *reason = "bad BYDAY";
                    return ICAL_RR_INVALID;
                }
                int ord = 0, wd = weekday_code(q + n - 2);
                if (wd < 0 || (n > 2 && !parse_int(q, n - 2, &ord, -53, 53)) || (n > 2 && ord == 0))
                {
                    *reason = "bad BYDAY";
                    return ICAL_RR_INVALID;
                }
                if (ord > 5 || ord < -5)
                {
                    unsupported = true;
                    why = "BYDAY rank beyond 5";
                }
                r->byday[r->nbyday].ord = (int8_t)ord;
                r->byday[r->nbyday].wd = (uint8_t)wd;
                r->nbyday++;
                q = e + 1;
            }
        }
        else if (name_is(name, nn, "BYMONTHDAY"))
        {
            const char *q = val;
            while (q < part_end)
            {
                const char *comma = memchr(q, ',', (size_t)(part_end - q));
                const char *e = comma ? comma : part_end;
                int v;
                if (r->nbymonthday >= ICAL_BYMONTHDAY_MAX || !parse_int(q, (size_t)(e - q), &v, -31, 31) || v == 0)
                {
                    *reason = "bad BYMONTHDAY";
                    return ICAL_RR_INVALID;
                }
                r->bymonthday[r->nbymonthday++] = (int8_t)v;
                q = e + 1;
            }
        }
        else if (name_is(name, nn, "BYMONTH"))
        {
            const char *q = val;
            while (q < part_end)
            {
                const char *comma = memchr(q, ',', (size_t)(part_end - q));
                const char *e = comma ? comma : part_end;
                int v;
                if (!parse_int(q, (size_t)(e - q), &v, 1, 12))
                {
                    /* "6L" of the Chinese calendars and the like */
                    unsupported = true;
                    why = "BYMONTH not a plain month number";
                    break;
                }
                r->bymonth |= (uint16_t)(1u << v);
                q = e + 1;
            }
        }
        else if (name_is(name, nn, "BYSETPOS"))
        {
            const char *q = val;
            while (q < part_end)
            {
                const char *comma = memchr(q, ',', (size_t)(part_end - q));
                const char *e = comma ? comma : part_end;
                int v;
                if (r->nsetpos >= ICAL_SETPOS_MAX || !parse_int(q, (size_t)(e - q), &v, -366, 366) || v == 0)
                {
                    *reason = "bad BYSETPOS";
                    return ICAL_RR_INVALID;
                }
                r->bysetpos[r->nsetpos++] = (int16_t)v;
                q = e + 1;
            }
        }
        else
        {
            unsupported = true;
            if (name_is(name, nn, "BYWEEKNO")) why = "BYWEEKNO";
            else if (name_is(name, nn, "BYYEARDAY")) why = "BYYEARDAY";
            else if (name_is(name, nn, "BYHOUR")) why = "BYHOUR";
            else if (name_is(name, nn, "BYMINUTE")) why = "BYMINUTE";
            else if (name_is(name, nn, "BYSECOND")) why = "BYSECOND";
            else why = "a rule part this code does not know";
        }
        p = part_end + 1;
    }

    if (r->freq == 0 && !unsupported)
    {
        *reason = "no FREQ";
        return ICAL_RR_INVALID;
    }
    if (!unsupported)
    {
        bool rank = false;
        for (int i = 0; i < r->nbyday; i++)
            if (r->byday[i].ord != 0)
                rank = true;
        if (rank && (r->freq == ICAL_FREQ_DAILY || r->freq == ICAL_FREQ_WEEKLY))
        {
            unsupported = true;
            why = "BYDAY with a rank in a DAILY or WEEKLY rule";
        }
        else if (rank && r->freq == ICAL_FREQ_YEARLY && r->bymonth == 0)
        {
            unsupported = true;
            why = "BYDAY with a rank in a YEARLY rule without BYMONTH";
        }
        else if (r->freq == ICAL_FREQ_WEEKLY && r->nbymonthday > 0)
        {
            unsupported = true;
            why = "BYMONTHDAY in a WEEKLY rule";
        }
    }
    if (unsupported)
    {
        *reason = why;
        return ICAL_RR_UNSUPPORTED;
    }
    return ICAL_RR_OK;
}

/* ------------------------------------------------------------------ generator */

#define GEN_MAX_PERIODS     200000
#define GEN_MAX_EMPTY       4000
#define GEN_MAX_YEAR        9999

static uint32_t byday_mask(const ical_rrule_t *r, int y, int m, int dim)
{
    const int wd1 = ical_weekday(ical_days_from_civil(y, m, 1));
    uint32_t mask = 0;
    for (int i = 0; i < r->nbyday; i++)
    {
        const int ord = r->byday[i].ord;
        const int first = 1 + (r->byday[i].wd - wd1 + 7) % 7;      /* first such weekday of the month, 1..7 */
        if (ord == 0)
        {
            for (int d = first; d <= dim; d += 7)
                mask |= 1u << d;
        }
        else if (ord > 0)
        {
            const int d = first + 7 * (ord - 1);
            if (d <= dim)
                mask |= 1u << d;
        }
        else
        {
            const int last = first + 7 * ((dim - first) / 7);
            const int d = last + 7 * (ord + 1);
            if (d >= 1)
                mask |= 1u << d;
        }
    }
    return mask;
}

static uint32_t bymonthday_mask(const ical_rrule_t *r, int dim)
{
    uint32_t mask = 0;
    for (int i = 0; i < r->nbymonthday; i++)
    {
        const int n = r->bymonthday[i];
        const int d = n > 0 ? n : dim + n + 1;
        if (d >= 1 && d <= dim)
            mask |= 1u << d;
    }
    return mask;
}

/* The days of month (y, m) the rule selects; d0 is the day of the month of DTSTART. Appends in order. */
static size_t month_days(const ical_rrule_t *r, int y, int m, int d0, int32_t *out, size_t n, size_t cap)
{
    const int dim = ical_days_in_month(y, m);
    uint32_t mask;
    if (r->nbymonthday && r->nbyday)
        mask = bymonthday_mask(r, dim) & byday_mask(r, y, m, dim);
    else if (r->nbymonthday)
        mask = bymonthday_mask(r, dim);
    else if (r->nbyday)
        mask = byday_mask(r, y, m, dim);
    else
        mask = (d0 <= dim) ? (1u << d0) : 0;
    const int64_t base = ical_days_from_civil(y, m, 1);
    for (int d = 1; d <= dim && n < cap; d++)
        if (mask & (1u << d))
            out[n++] = (int32_t)(base + d - 1);
    return n;
}

static void sort_unique(int32_t *a, size_t *n)
{
    for (size_t i = 1; i < *n; i++)
    {
        const int32_t v = a[i];
        size_t j = i;
        while (j > 0 && a[j - 1] > v)
        {
            a[j] = a[j - 1];
            j--;
        }
        a[j] = v;
    }
    size_t w = 0;
    for (size_t i = 0; i < *n; i++)
        if (w == 0 || a[w - 1] != a[i])
            a[w++] = a[i];
    *n = w;
}

static void apply_setpos(const ical_rrule_t *r, int32_t *a, size_t *n)
{
    if (r->nsetpos == 0)
        return;
    int32_t picked[ICAL_SETPOS_MAX];
    size_t np = 0;
    for (int i = 0; i < r->nsetpos; i++)
    {
        const int sp = r->bysetpos[i];
        const long idx = sp > 0 ? sp - 1 : (long)*n + sp;
        if (idx >= 0 && idx < (long)*n)
            picked[np++] = a[idx];
    }
    memcpy(a, picked, np * sizeof(a[0]));
    *n = np;
    sort_unique(a, n);
}

typedef struct {
    const ical_rrule_t *r;
    int64_t d0;                 /* dtstart_day */
    int     y0, m0, dd0, wd0;
    int64_t ws0;                /* start of the week of DTSTART */
    int32_t *cand;
    size_t  cap;
} gen_t;

/* Fills g->cand with the days of period k; returns the count, -1 when the period is past year 9999, -2 on overflow. */
static long build_period(const gen_t *g, int64_t k)
{
    const ical_rrule_t *r = g->r;
    int32_t *c = g->cand;
    size_t n = 0;

    switch (r->freq)
    {
        case ICAL_FREQ_DAILY:
        {
            const int64_t day = g->d0 + k * r->interval;
            int y, m, d;
            ical_civil_from_days(day, &y, &m, &d);
            if (y > GEN_MAX_YEAR)
                return -1;
            bool ok = true;
            if (r->bymonth && !(r->bymonth & (1u << m)))
                ok = false;
            if (ok && r->nbymonthday && !(bymonthday_mask(r, ical_days_in_month(y, m)) & (1u << d)))
                ok = false;
            if (ok && r->nbyday)
            {
                const int wd = ical_weekday(day);
                bool hit = false;
                for (int i = 0; i < r->nbyday; i++)
                    if (r->byday[i].wd == wd)
                        hit = true;
                ok = hit;
            }
            if (ok)
                c[n++] = (int32_t)day;
            break;
        }
        case ICAL_FREQ_WEEKLY:
        {
            const int64_t ws = g->ws0 + 7 * (int64_t)r->interval * k;
            int y, m, d;
            ical_civil_from_days(ws, &y, &m, &d);
            if (y > GEN_MAX_YEAR)
                return -1;
            if (r->nbyday == 0)
                c[n++] = (int32_t)(ws + (g->wd0 - r->wkst + 7) % 7);
            else
                for (int i = 0; i < r->nbyday; i++)
                    c[n++] = (int32_t)(ws + (r->byday[i].wd - r->wkst + 7) % 7);
            if (r->bymonth)
            {
                size_t w = 0;
                for (size_t i = 0; i < n; i++)
                {
                    ical_civil_from_days(c[i], &y, &m, &d);
                    if (r->bymonth & (1u << m))
                        c[w++] = c[i];
                }
                n = w;
            }
            sort_unique(c, &n);
            break;
        }
        case ICAL_FREQ_MONTHLY:
        {
            const int64_t mi = (int64_t)g->y0 * 12 + (g->m0 - 1) + k * r->interval;
            const int y = (int)ical_floor_div(mi, 12);
            const int m = (int)(mi - (int64_t)y * 12) + 1;
            if (y > GEN_MAX_YEAR)
                return -1;
            if (r->bymonth && !(r->bymonth & (1u << m)))
                break;
            n = month_days(r, y, m, g->dd0, c, n, g->cap);
            break;
        }
        case ICAL_FREQ_YEARLY:
        {
            const int64_t y64 = g->y0 + k * r->interval;
            if (y64 > GEN_MAX_YEAR)
                return -1;
            const int y = (int)y64;
            for (int m = 1; m <= 12; m++)
            {
                if (r->bymonth)
                {
                    if (!(r->bymonth & (1u << m)))
                        continue;
                }
                else if (r->nbyday == 0 && r->nbymonthday == 0)
                {
                    if (m != g->m0)
                        continue;
                }
                n = month_days(r, y, m, g->dd0, c, n, g->cap);
                if (n >= g->cap)
                    return -2;
            }
            break;
        }
        default:
            return -1;
    }
    sort_unique(c, &n);
    apply_setpos(r, c, &n);
    return (long)n;
}

ical_gen_t ical_rrule_generate(const ical_rrule_t *r, int64_t dtstart_day, int64_t lo_day,
                               int32_t *scratch, size_t cap, ical_day_fn fn, void *user)
{
    gen_t g = { .r = r, .d0 = dtstart_day, .cand = scratch, .cap = cap };
    ical_civil_from_days(dtstart_day, &g.y0, &g.m0, &g.dd0);
    g.wd0 = ical_weekday(dtstart_day);
    g.ws0 = dtstart_day - (g.wd0 - r->wkst + 7) % 7;

    int64_t k = 0;
    if (r->count == 0 && lo_day > dtstart_day)
    {
        switch (r->freq)
        {
            case ICAL_FREQ_DAILY:
                k = ical_floor_div(lo_day - dtstart_day, r->interval);
                break;
            case ICAL_FREQ_WEEKLY:
                k = ical_floor_div(lo_day - g.ws0, 7 * (int64_t)r->interval);
                break;
            case ICAL_FREQ_MONTHLY:
            {
                int y, m, d;
                ical_civil_from_days(lo_day, &y, &m, &d);
                k = ical_floor_div((int64_t)y * 12 + (m - 1) - ((int64_t)g.y0 * 12 + (g.m0 - 1)), r->interval);
                break;
            }
            case ICAL_FREQ_YEARLY:
            {
                int y, m, d;
                ical_civil_from_days(lo_day, &y, &m, &d);
                k = ical_floor_div(y - g.y0, r->interval);
                break;
            }
            default:
                break;
        }
        if (k < 0)
            k = 0;
    }

    int32_t emitted = 0;
    unsigned empty = 0, periods = 0;
    for (;; k++)
    {
        if (++periods > GEN_MAX_PERIODS)
            return ICAL_GEN_LIMIT;
        const long n = build_period(&g, k);
        if (n == -1)
            return ICAL_GEN_DONE;
        if (n == -2)
            return ICAL_GEN_LIMIT;
        if (n == 0)
        {
            if (++empty > GEN_MAX_EMPTY)
                return ICAL_GEN_DONE;
            continue;
        }
        empty = 0;
        for (long i = 0; i < n; i++)
        {
            const int64_t day = scratch[i];
            if (day < dtstart_day)
                continue;
            if (r->count && emitted >= r->count)
                return ICAL_GEN_DONE;
            emitted++;
            if (!fn(user, day))
                return ICAL_GEN_DONE;
        }
        if (r->count && emitted >= r->count)
            return ICAL_GEN_DONE;
    }
}
