/* iCalendar feed reader: see ical.h for what it understands and what it leaves out.
 *
 * The feed is read in three passes over the same text, which is first unfolded in place and cut into NUL-ended lines:
 *   1. the VTIMEZONE blocks (zones the events refer to may come after them);
 *   2. the VEVENT blocks with a RECURRENCE-ID (the moved or changed occurrences, which hide an occurrence of their
 *      master wherever the master is);
 *   3. every other VEVENT: the occurrences in the window are listed.
 * All the memory is one context from malloc(): nothing large lives on the stack. */

#include "ical.h"
#include "ical_priv.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MAX_ZONES           16
#define MAX_OBS             64
#define MAX_TZ_RDATES       256
#define MAX_OVERRIDES       4096
#define MAX_EXDATES         4096
#define MAX_RDATES          1024
#define OVERRIDE_LOOKBACK   (400LL * 86400)
#define SCRATCH_DAYS        372
#define MAX_SKIP_LOGS       6

typedef struct {
    bool                valid;
    bool                date_only;
    const ical_zone_t  *zone;
    int64_t             wall;           /* naive seconds (a date: its midnight) */
} dt_t;

typedef struct {
    int64_t v;                          /* UTC instant, or a day number when date */
    bool    date;
} xdate_t;

typedef struct {
    uint64_t    hash;
    int64_t     rid;
    bool        future;
} ovr_t;

typedef struct {
    bool            has_start, has_end, has_dur, has_rrule, has_rid, has_uid, cancelled, rid_future;
    bool            rule_ok, ex_overflow;
    dt_t            start, end, rid;
    int64_t         dur;
    ical_rrule_t    rrule;
    const char     *rule_reason;
    const char     *summary;
    size_t          summary_len;
    const char     *location;
    size_t          location_len;
    uint64_t        uid_hash;
} vevent_t;

typedef struct {
    const ical_options_t   *opt;
    ical_stats_t           *st;
    char                   *lines, *lines_end;
    bool                    has_begin, has_end;
    bool                    truncated_block;

    ical_zone_t             utc_zone, board_zone;
    const ical_zone_t      *board;
    ical_zone_t             zones[MAX_ZONES];
    int                     nzones;
    ical_obs_t              obs[MAX_OBS];
    int                     nobs;
    int64_t                 tz_rdates[MAX_TZ_RDATES];
    int                     ntz_rdates;

    ovr_t                  *ov;
    size_t                  nov, capov;
    bool                    ov_overflow;

    xdate_t                *ex;
    size_t                  nex, capex;
    xdate_t                *rd;
    size_t                  nrd, caprd;

    int32_t                 scratch[SCRATCH_DAYS];
    ical_event_t           *out;
    size_t                  max_out, nout;
    vevent_t                ev;

    unsigned                skip_logs;
    const char             *first_unknown_tzid;
    size_t                  first_unknown_tzid_len;
    char                    msg[160];
} ctx_t;

/* ------------------------------------------------------------------ small helpers */

static void logf_(ctx_t *c, const char *fmt, ...)
{
    if (c->opt->log == NULL)
        return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c->msg, sizeof(c->msg), fmt, ap);
    va_end(ap);
    c->opt->log(c->opt->log_user, c->msg);
}

const char *ical_status_text(ical_status_t s)
{
    switch (s)
    {
        case ICAL_OK:               return "ok";
        case ICAL_ERR_ARG:          return "bad arguments";
        case ICAL_ERR_NOMEM:        return "no memory";
        case ICAL_ERR_NOT_ICAL:     return "not an iCalendar feed";
        case ICAL_ERR_TRUNCATED:    return "feed cut short";
        case ICAL_ERR_LIMIT:        return "too many changed occurrences";
        default:                    return "?";
    }
}

static bool is_digits(const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (!isdigit((unsigned char)s[i]))
            return false;
    return true;
}

static int num(const char *s, int n)
{
    int v = 0;
    for (int i = 0; i < n; i++)
        v = v * 10 + (s[i] - '0');
    return v;
}

static bool line_is(const char *l, size_t n, const char *text)
{
    const size_t t = strlen(text);
    return n == t && strncasecmp(l, text, t) == 0;
}

static bool line_starts(const char *l, size_t n, const char *text)
{
    const size_t t = strlen(text);
    return n >= t && strncasecmp(l, text, t) == 0;
}

/* ------------------------------------------------------------------ unfolding */

/* Unfolds the lines (RFC 5545 3.1) and ends each logical line with a NUL. Returns the end of the text. */
static char *unfold(char *buf, size_t len)
{
    const char *r = buf, *e = buf + len;
    char *w = buf;
    while (r < e)
    {
        char ch = *r;
        if (ch == '\r' && r + 1 < e && r[1] == '\n')
        {
            r++;
            ch = '\n';
        }
        if (ch == '\n')
        {
            r++;
            if (r < e && (*r == ' ' || *r == '\t'))
            {
                r++;                        /* a fold: the line goes on */
                continue;
            }
            *w++ = '\0';
            continue;
        }
        *w++ = ch;
        r++;
    }
    if (w > buf && w[-1] != '\0')
        *w++ = '\0';
    return w;
}

/* ------------------------------------------------------------------ properties */

typedef struct {
    const char *name;   size_t nlen;
    const char *params; size_t plen;        /* without the first ';' */
    const char *value;  size_t vlen;
} prop_t;

static bool split_prop(const char *line, size_t n, prop_t *p)
{
    size_t i = 0;
    while (i < n && line[i] != ';' && line[i] != ':')
        i++;
    if (i >= n)
        return false;
    p->name = line;
    p->nlen = i;
    p->params = line + i;
    p->plen = 0;
    if (line[i] == ';')
    {
        const size_t b = ++i;
        bool quoted = false;
        while (i < n && (quoted || line[i] != ':'))
        {
            if (line[i] == '"')
                quoted = !quoted;
            i++;
        }
        if (i >= n)
            return false;
        p->params = line + b;
        p->plen = i - b;
    }
    p->value = line + i + 1;
    p->vlen = n - i - 1;
    return true;
}

static bool pname_is(const prop_t *p, const char *name)
{
    return p->nlen == strlen(name) && strncasecmp(p->name, name, p->nlen) == 0;
}

/* The value of the parameter `key` of a property (quotes removed), or false. */
static bool param_get(const char *params, size_t plen, const char *key, const char **val, size_t *vlen)
{
    const size_t kn = strlen(key);
    size_t i = 0;
    while (i < plen)
    {
        size_t j = i;
        bool quoted = false;
        while (j < plen && (quoted || params[j] != ';'))
        {
            if (params[j] == '"')
                quoted = !quoted;
            j++;
        }
        if (j - i > kn && params[i + kn] == '=' && strncasecmp(params + i, key, kn) == 0)
        {
            const char *v = params + i + kn + 1;
            size_t n = j - i - kn - 1;
            if (n >= 2 && v[0] == '"' && v[n - 1] == '"')
            {
                v++;
                n -= 2;
            }
            *val = v;
            *vlen = n;
            return true;
        }
        i = j + 1;
    }
    return false;
}

static uint64_t fnv64(const char *s, size_t n)
{
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; i++)
    {
        h ^= (unsigned char)s[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static void trim(const char **s, size_t *n)
{
    while (*n > 0 && isspace((unsigned char)(*s)[0]))
    {
        (*s)++;
        (*n)--;
    }
    while (*n > 0 && isspace((unsigned char)(*s)[*n - 1]))
        (*n)--;
}

/* ------------------------------------------------------------------ date and time values */

static const ical_zone_t *find_zone(const ctx_t *c, const char *tzid, size_t n)
{
    for (int i = 0; i < c->nzones; i++)
        if (c->zones[i].tzid_len == n && memcmp(c->zones[i].tzid, tzid, n) == 0)
            return &c->zones[i];
    return NULL;
}

/* One value of DTSTART, DTEND, RECURRENCE-ID, EXDATE, RDATE: a date or a date-time, with the parameters of its
 * property. Nothing is written on failure. */
static bool parse_dt(ctx_t *c, const char *params, size_t plen, const char *v, size_t n, dt_t *out)
{
    trim(&v, &n);
    const char *pv;
    size_t pn;
    bool date = (n == 8);
    if (param_get(params, plen, "VALUE", &pv, &pn) && pn == 4 && strncasecmp(pv, "DATE", 4) == 0)
        date = true;

    if (n < 8 || !is_digits(v, 8))
        return false;
    const int y = num(v, 4), mo = num(v + 4, 2), d = num(v + 6, 2);
    if (mo < 1 || mo > 12 || d < 1 || d > ical_days_in_month(y, mo))
        return false;
    const int64_t day = ical_days_from_civil(y, mo, d);

    if (date)
    {
        if (n != 8)
            return false;
        out->valid = true;
        out->date_only = true;
        out->zone = c->board;
        out->wall = day * 86400;
        return true;
    }
    if ((n != 15 && n != 16) || v[8] != 'T' || !is_digits(v + 9, 6))
        return false;
    const int h = num(v + 9, 2), mi = num(v + 11, 2), se = num(v + 13, 2);
    if (h > 23 || mi > 59 || se > 60 || (n == 16 && v[15] != 'Z'))
        return false;

    out->valid = true;
    out->date_only = false;
    out->wall = day * 86400 + h * 3600 + mi * 60 + (se > 59 ? 59 : se);
    if (n == 16)
        out->zone = &c->utc_zone;
    else if (param_get(params, plen, "TZID", &pv, &pn))
    {
        out->zone = find_zone(c, pv, pn);
        if (out->zone == NULL)
        {
            out->zone = c->board;
            c->st->unknown_tzid++;
            if (c->first_unknown_tzid == NULL)
            {
                c->first_unknown_tzid = pv;
                c->first_unknown_tzid_len = pn;
            }
        }
    }
    else
        out->zone = c->board;
    return true;
}

static int64_t dt_instant(const dt_t *d)
{
    return ical_zone_local_to_utc(d->zone, d->wall);
}

/* [+-]P[nW][nD][T[nH][nM][nS]] in seconds. */
static bool parse_duration(const char *v, size_t n, int64_t *out)
{
    trim(&v, &n);
    size_t i = 0;
    int sign = 1;
    if (i < n && (v[i] == '+' || v[i] == '-'))
        sign = v[i++] == '-' ? -1 : 1;
    if (i >= n || toupper((unsigned char)v[i]) != 'P')
        return false;
    i++;
    int64_t total = 0, cur = 0;
    bool in_time = false, any = false, have = false;
    for (; i < n; i++)
    {
        const char ch = (char)toupper((unsigned char)v[i]);
        if (isdigit((unsigned char)ch))
        {
            cur = cur * 10 + (ch - '0');
            have = true;
            if (cur > 100000000)
                return false;
            continue;
        }
        if (ch == 'T')
        {
            in_time = true;
            continue;
        }
        if (!have)
            return false;
        switch (ch)
        {
            case 'W': total += cur * 7 * 86400; break;
            case 'D': total += cur * 86400; break;
            case 'H': total += cur * 3600; break;
            case 'M': total += in_time ? cur * 60 : 0; break;
            case 'S': total += cur; break;
            default: return false;
        }
        any = true;
        cur = 0;
        have = false;
    }
    if (!any || have)
        return false;
    *out = sign * total;
    return true;
}

/* ------------------------------------------------------------------ VTIMEZONE (pass 1) */

static bool parse_offset(const char *v, size_t n, int32_t *out)
{
    trim(&v, &n);
    if ((n != 5 && n != 7) || (v[0] != '+' && v[0] != '-') || !is_digits(v + 1, n - 1))
        return false;
    const int h = num(v + 1, 2), m = num(v + 3, 2), s = n == 7 ? num(v + 5, 2) : 0;
    const int t = h * 3600 + m * 60 + s;
    *out = v[0] == '-' ? -t : t;
    return true;
}

typedef struct {
    bool            have_start, have_from, have_to;
    ical_obs_t      o;
    size_t          rdate_mark;
} obs_build_t;

static void parse_vtimezone(ctx_t *c, char *first, char *end)
{
    const char *tzid = NULL;
    size_t tzid_len = 0;
    const int first_obs = c->nobs;
    const int rd_mark = c->ntz_rdates;
    bool ok = true, in_obs = false;
    obs_build_t b;
    memset(&b, 0, sizeof(b));

    for (char *l = first; l < end;)
    {
        const size_t n = strlen(l);
        const char *line = l;
        l += n + 1;
        if (n == 0)
            continue;
        if (line_is(line, n, "BEGIN:STANDARD") || line_is(line, n, "BEGIN:DAYLIGHT"))
        {
            memset(&b, 0, sizeof(b));
            b.o.rdate_first = (uint16_t)c->ntz_rdates;
            in_obs = true;
            continue;
        }
        if (line_is(line, n, "END:STANDARD") || line_is(line, n, "END:DAYLIGHT"))
        {
            if (in_obs && b.have_start && b.have_from && b.have_to)
            {
                if (c->nobs < MAX_OBS)
                    c->obs[c->nobs++] = b.o;
                else
                    ok = false;
            }
            in_obs = false;
            continue;
        }
        prop_t p;
        if (!split_prop(line, n, &p))
            continue;
        if (!in_obs)
        {
            if (pname_is(&p, "TZID") && tzid == NULL)
            {
                tzid = p.value;
                tzid_len = p.vlen;
                trim(&tzid, &tzid_len);
            }
            continue;
        }
        if (pname_is(&p, "DTSTART"))
        {
            dt_t d = { 0 };
            if (parse_dt(c, p.params, p.plen, p.value, p.vlen, &d) && !d.date_only)
            {
                b.o.dtstart_wall = d.wall;
                b.have_start = true;
            }
        }
        else if (pname_is(&p, "TZOFFSETFROM"))
            b.have_from = parse_offset(p.value, p.vlen, &b.o.off_from);
        else if (pname_is(&p, "TZOFFSETTO"))
            b.have_to = parse_offset(p.value, p.vlen, &b.o.off_to);
        else if (pname_is(&p, "RRULE"))
        {
            const char *why;
            if (ical_rrule_parse(p.value, p.vlen, &b.o.rule, &why) == ICAL_RR_OK)
                b.o.has_rule = true;
            else
                ok = false;                 /* a zone we cannot read is not used */
        }
        else if (pname_is(&p, "RDATE"))
        {
            const char *q = p.value, *e = p.value + p.vlen;
            while (q < e)
            {
                const char *comma = memchr(q, ',', (size_t)(e - q));
                const char *ve = comma ? comma : e;
                dt_t d = { 0 };
                const char *slash = memchr(q, '/', (size_t)(ve - q));
                if (parse_dt(c, p.params, p.plen, q, (size_t)((slash ? slash : ve) - q), &d) && !d.date_only &&
                        c->ntz_rdates < MAX_TZ_RDATES)
                {
                    c->tz_rdates[c->ntz_rdates++] = d.wall;
                    b.o.rdate_count++;
                }
                else
                    ok = false;
                q = ve + 1;
            }
        }
    }

    if (!ok || tzid == NULL || tzid_len == 0 || c->nobs == first_obs || c->nzones >= MAX_ZONES ||
            find_zone(c, tzid, tzid_len) != NULL)
    {
        c->nobs = first_obs;                /* the zone is dropped; a TZID that names it is read in the board zone */
        c->ntz_rdates = rd_mark;
        return;
    }
    ical_zone_t *z = &c->zones[c->nzones++];
    memset(z, 0, sizeof(*z));
    z->kind = ICAL_ZONE_VTZ;
    z->tzid = tzid;
    z->tzid_len = tzid_len;
    z->obs = &c->obs[first_obs];
    z->obs_count = (uint16_t)(c->nobs - first_obs);
    z->rdates = c->tz_rdates;
    c->st->zones++;
}

/* ------------------------------------------------------------------ VEVENT blocks */

/* Next VEVENT at or after *cursor: its first line after BEGIN, and the END:VEVENT line. A block with no end (the
 * feed was cut) is not returned. */
static bool next_vevent(ctx_t *c, char **cursor, char **first, char **end)
{
    char *p = *cursor;
    while (p < c->lines_end)
    {
        const size_t n = strlen(p);
        char *line = p;
        p += n + 1;
        if (!line_is(line, n, "BEGIN:VEVENT"))
            continue;
        *first = p;
        while (p < c->lines_end)
        {
            const size_t m = strlen(p);
            if (line_is(p, m, "END:VEVENT"))
            {
                *end = p;
                *cursor = p + m + 1;
                return true;
            }
            p += m + 1;
        }
        c->truncated_block = true;
        break;
    }
    *cursor = c->lines_end;
    return false;
}

static bool push_xdate(xdate_t **arr, size_t *n, size_t *cap, size_t max, xdate_t v)
{
    if (*n >= max)
        return false;
    if (*n == *cap)
    {
        const size_t nc = *cap ? *cap * 2 : 32;
        xdate_t *g = realloc(*arr, nc * sizeof(**arr));
        if (g == NULL)
            return false;
        *arr = g;
        *cap = nc;
    }
    (*arr)[(*n)++] = v;
    return true;
}

/* Reads the properties of one VEVENT. full false: only UID and RECURRENCE-ID (pass 2). */
static void parse_vevent(ctx_t *c, char *first, char *end, bool full)
{
    vevent_t *ev = &c->ev;
    memset(ev, 0, sizeof(*ev));
    c->nex = 0;
    c->nrd = 0;
    int depth = 0;

    for (char *l = first; l < end;)
    {
        const size_t n = strlen(l);
        const char *line = l;
        l += n + 1;
        if (n == 0)
            continue;
        if (line_starts(line, n, "BEGIN:"))
        {
            depth++;
            continue;
        }
        if (line_starts(line, n, "END:"))
        {
            if (depth > 0)
                depth--;
            continue;
        }
        if (depth > 0)
            continue;
        prop_t p;
        if (!split_prop(line, n, &p))
            continue;

        if (pname_is(&p, "UID"))
        {
            if (!ev->has_uid)
            {
                const char *v = p.value;
                size_t vn = p.vlen;
                trim(&v, &vn);
                ev->uid_hash = fnv64(v, vn);
                ev->has_uid = true;
            }
        }
        else if (pname_is(&p, "RECURRENCE-ID"))
        {
            if (!ev->has_rid)
            {
                ev->has_rid = parse_dt(c, p.params, p.plen, p.value, p.vlen, &ev->rid);
                const char *rv;
                size_t rn;
                if (param_get(p.params, p.plen, "RANGE", &rv, &rn) && rn == 13 &&
                        strncasecmp(rv, "THISANDFUTURE", 13) == 0)
                    ev->rid_future = true;
            }
        }
        else if (!full)
            continue;
        else if (pname_is(&p, "DTSTART"))
        {
            if (!ev->has_start)
                ev->has_start = parse_dt(c, p.params, p.plen, p.value, p.vlen, &ev->start);
        }
        else if (pname_is(&p, "DTEND"))
        {
            if (!ev->has_end)
                ev->has_end = parse_dt(c, p.params, p.plen, p.value, p.vlen, &ev->end);
        }
        else if (pname_is(&p, "DURATION"))
        {
            if (!ev->has_dur)
            {
                int64_t d;
                if (parse_duration(p.value, p.vlen, &d) && d >= 0)
                {
                    ev->dur = d;
                    ev->has_dur = true;
                }
            }
        }
        else if (pname_is(&p, "RRULE"))
        {
            if (!ev->has_rrule)
            {
                ev->has_rrule = true;
                ev->rule_ok = ical_rrule_parse(p.value, p.vlen, &ev->rrule, &ev->rule_reason) == ICAL_RR_OK;
            }
        }
        else if (pname_is(&p, "EXDATE") || pname_is(&p, "RDATE"))
        {
            const bool is_ex = pname_is(&p, "EXDATE");
            const char *q = p.value, *e = p.value + p.vlen;
            while (q < e)
            {
                const char *comma = memchr(q, ',', (size_t)(e - q));
                const char *ve = comma ? comma : e;
                const char *slash = is_ex ? NULL : memchr(q, '/', (size_t)(ve - q));    /* RDATE PERIOD: the start */
                dt_t d = { 0 };
                if (parse_dt(c, p.params, p.plen, q, (size_t)((slash ? slash : ve) - q), &d))
                {
                    xdate_t x = { d.date_only ? ical_floor_div(d.wall, 86400) : dt_instant(&d), d.date_only };
                    if (!is_ex && d.date_only)
                    {
                        x.v = dt_instant(&d);       /* an RDATE is always kept as an instant */
                        x.date = false;
                    }
                    bool pushed = is_ex ? push_xdate(&c->ex, &c->nex, &c->capex, MAX_EXDATES, x)
                                        : push_xdate(&c->rd, &c->nrd, &c->caprd, MAX_RDATES, x);
                    if (!pushed)
                        ev->ex_overflow = true;
                }
                q = ve + 1;
            }
        }
        else if (pname_is(&p, "SUMMARY"))
        {
            if (ev->summary == NULL)
            {
                ev->summary = p.value;
                ev->summary_len = p.vlen;
            }
        }
        else if (pname_is(&p, "LOCATION"))
        {
            if (ev->location == NULL)
            {
                ev->location = p.value;
                ev->location_len = p.vlen;
            }
        }
        else if (pname_is(&p, "STATUS"))
        {
            const char *v = p.value;
            size_t vn = p.vlen;
            trim(&v, &vn);
            if (vn == 9 && strncasecmp(v, "CANCELLED", 9) == 0)
                ev->cancelled = true;
        }
    }
}

/* ------------------------------------------------------------------ overrides (pass 2) */

static int ovr_cmp(const void *a, const void *b)
{
    const ovr_t *x = a, *y = b;
    if (x->hash != y->hash)
        return x->hash < y->hash ? -1 : 1;
    if (x->rid != y->rid)
        return x->rid < y->rid ? -1 : 1;
    return 0;
}

static void collect_overrides(ctx_t *c)
{
    char *cursor = c->lines, *first, *end;
    const uint32_t unknown_before = c->st->unknown_tzid;    /* counted again by pass 3 */
    while (next_vevent(c, &cursor, &first, &end))
    {
        parse_vevent(c, first, end, false);
        const vevent_t *ev = &c->ev;
        if (!ev->has_rid || !ev->has_uid)
            continue;
        c->st->overrides++;
        const int64_t rid = dt_instant(&ev->rid);
        const bool near = rid >= c->opt->now - OVERRIDE_LOOKBACK && rid < c->opt->window_end + 86400;
        if (!(near || (ev->rid_future && rid < c->opt->window_end)))
            continue;
        if (c->nov >= MAX_OVERRIDES)
        {
            c->ov_overflow = true;
            c->st->unknown_tzid = unknown_before;
            return;
        }
        if (c->nov == c->capov)
        {
            const size_t nc = c->capov ? c->capov * 2 : 64;
            ovr_t *g = realloc(c->ov, nc * sizeof(*g));
            if (g == NULL)
            {
                c->ov_overflow = true;
                return;
            }
            c->ov = g;
            c->capov = nc;
        }
        c->ov[c->nov++] = (ovr_t){ ev->uid_hash, rid, ev->rid_future };
    }
    c->st->unknown_tzid = unknown_before;
    if (c->nov > 1)
        qsort(c->ov, c->nov, sizeof(*c->ov), ovr_cmp);
}

static bool overridden(const ctx_t *c, uint64_t hash, int64_t start)
{
    size_t lo = 0, hi = c->nov;
    while (lo < hi)
    {
        const size_t mid = (lo + hi) / 2;
        if (c->ov[mid].hash < hash)
            lo = mid + 1;
        else
            hi = mid;
    }
    for (size_t i = lo; i < c->nov && c->ov[i].hash == hash; i++)
    {
        if (c->ov[i].rid == start)
            return true;
        if (c->ov[i].future && start >= c->ov[i].rid)
            return true;
    }
    return false;
}

/* ------------------------------------------------------------------ text */

/* Copies an iCalendar TEXT value: \n becomes a space, \, \; \\ lose their backslash, control characters become spaces,
 * a byte sequence that is not UTF-8 becomes '?'; cut on a character boundary at size - 1 bytes. */
static void copy_text(const char *s, size_t n, char *out, size_t size)
{
    size_t w = 0, i = 0;
    while (i < n && w + 1 < size)
    {
        unsigned char ch = (unsigned char)s[i];
        if (ch == '\\' && i + 1 < n)
        {
            const char nx = s[i + 1];
            i += 2;
            out[w++] = (nx == 'n' || nx == 'N') ? ' ' : nx;
            continue;
        }
        if (ch < 0x20 || ch == 0x7f)
        {
            out[w++] = ' ';
            i++;
            continue;
        }
        if (ch < 0x80)
        {
            out[w++] = (char)ch;
            i++;
            continue;
        }
        size_t len = (ch >= 0xF0 && ch <= 0xF4) ? 4 : (ch >= 0xE0) ? 3 : (ch >= 0xC2 && ch < 0xE0) ? 2 : 0;
        if (ch > 0xF4)
            len = 0;
        bool good = len > 0 && i + len <= n;
        for (size_t k = 1; good && k < len; k++)
            if (((unsigned char)s[i + k] & 0xC0) != 0x80)
                good = false;
        if (!good)
        {
            out[w++] = '?';
            i++;
            continue;
        }
        if (w + len >= size)
            break;
        memcpy(out + w, s + i, len);
        w += len;
        i += len;
    }
    out[w] = '\0';
    while (w > 0 && out[w - 1] == ' ')
        out[--w] = '\0';
    size_t b = 0;
    while (out[b] == ' ')
        b++;
    if (b > 0)
        memmove(out, out + b, strlen(out + b) + 1);
}

/* ------------------------------------------------------------------ the list of events */

static bool before(int64_t s1, int64_t e1, int64_t s2, int64_t e2)
{
    return s1 < s2 || (s1 == s2 && e1 < e2);
}

static void emit(ctx_t *c, const vevent_t *ev, int64_t start, int64_t end, bool all_day)
{
    c->st->in_window++;
    size_t pos = 0;
    while (pos < c->nout && !before(start, end, c->out[pos].start, c->out[pos].end))
        pos++;
    if (pos >= c->max_out)
        return;
    if (c->nout < c->max_out)
        c->nout++;
    if (pos < c->nout - 1)
        memmove(&c->out[pos + 1], &c->out[pos], (c->nout - 1 - pos) * sizeof(c->out[0]));
    ical_event_t *o = &c->out[pos];
    o->start = start;
    o->end = end;
    o->all_day = all_day;
    copy_text(ev->summary ? ev->summary : "", ev->summary ? ev->summary_len : 0, o->summary, sizeof(o->summary));
    copy_text(ev->location ? ev->location : "", ev->location ? ev->location_len : 0, o->location,
            sizeof(o->location));
}

static bool excluded(const ctx_t *c, int64_t start, int64_t day)
{
    for (size_t i = 0; i < c->nex; i++)
    {
        if (c->ex[i].date ? c->ex[i].v == day : c->ex[i].v == start)
            return true;
    }
    return false;
}

/* One occurrence: keep it when it is on in the window and was not removed or replaced. */
static void consider(ctx_t *c, const vevent_t *ev, int64_t start, int64_t end, bool all_day, int64_t day)
{
    const ical_options_t *o = c->opt;
    if (start >= o->window_end)
        return;
    if (end > start ? end <= o->now : start < o->now)
        return;
    if (!ev->has_rid)
    {
        if (excluded(c, start, day))
            return;
        if (ev->has_uid && c->nov > 0 && overridden(c, ev->uid_hash, start))
            return;
    }
    emit(c, ev, start, end, all_day);
}

typedef struct {
    ctx_t              *c;
    const vevent_t     *ev;
    const ical_zone_t  *zone;
    bool                all_day;
    int64_t             tod;
    int64_t             dur;
    int64_t             ndays;
    int64_t             lo_day;
    bool                until_day_set, until_inst_set;
    int64_t             until_day, until_inst;
} expand_t;

static bool expand_cb(void *user, int64_t day)
{
    expand_t *x = user;
    if (x->until_day_set && day > x->until_day)
        return false;
    if (day < x->lo_day)
        return true;
    const int64_t start = ical_zone_local_to_utc(x->zone, day * 86400 + x->tod);
    if (x->until_inst_set && start > x->until_inst)
        return false;
    if (start >= x->c->opt->window_end)
        return false;
    const int64_t end = x->all_day ? ical_zone_local_to_utc(x->zone, (day + x->ndays) * 86400) : start + x->dur;
    consider(x->c, x->ev, start, end, x->all_day, day);
    return true;
}

static void process_vevent(ctx_t *c)
{
    const vevent_t *ev = &c->ev;
    c->st->vevents++;
    if (ev->cancelled)
    {
        c->st->cancelled++;
        return;
    }
    if (!ev->has_start)
    {
        c->st->invalid++;
        return;
    }

    const bool all_day = ev->start.date_only;
    const ical_zone_t *zone = ev->start.zone;
    const int64_t start0 = dt_instant(&ev->start);
    int64_t dur = 0, ndays = 1;
    if (all_day)
    {
        const int64_t sday = ical_floor_div(ev->start.wall, 86400);
        if (ev->has_end)
            ndays = ical_floor_div(ev->end.wall, 86400) - sday;
        else if (ev->has_dur)
            ndays = (ev->dur + 86399) / 86400;
        if (ndays < 1)
            ndays = 1;
    }
    else if (ev->has_end)
    {
        dur = dt_instant(&ev->end) - start0;
        if (dur < 0)
            dur = 0;
    }
    else if (ev->has_dur)
        dur = ev->dur;

    const bool recurring = !ev->has_rid && (ev->has_rrule || c->nrd > 0);
    if (!recurring)
    {
        const int64_t end = all_day ? ical_zone_local_to_utc(zone, (ical_floor_div(ev->start.wall, 86400) + ndays) * 86400)
                                    : start0 + dur;
        consider(c, ev, start0, end, all_day, ical_floor_div(ev->start.wall, 86400));
        return;
    }

    if (ev->has_rrule && !ev->rule_ok)
    {
        c->st->skipped_series++;
        if (c->skip_logs++ < MAX_SKIP_LOGS)
            logf_(c, "series left out, rule not expanded: %s", ev->rule_reason ? ev->rule_reason : "?");
        return;
    }
    if (ev->ex_overflow)
    {
        c->st->skipped_series++;
        if (c->skip_logs++ < MAX_SKIP_LOGS)
            logf_(c, "series left out: too many EXDATE or RDATE");
        return;
    }
    c->st->recurring++;

    const int64_t sday = ical_floor_div(ev->start.wall, 86400);
    const int64_t span = all_day ? ndays * 86400 : dur;
    expand_t x = {
        .c = c, .ev = ev, .zone = zone, .all_day = all_day,
        .tod = ev->start.wall - sday * 86400, .dur = dur, .ndays = ndays,
        .lo_day = ical_floor_div(c->opt->now - span, 86400) - 2,
    };

    if (ev->has_rrule)
    {
        const ical_rrule_t *r = &ev->rrule;
        if (r->until_kind == ICAL_UNTIL_DATE)
        {
            x.until_day_set = true;
            x.until_day = r->until;
        }
        else if (r->until_kind == ICAL_UNTIL_UTC)
        {
            x.until_inst_set = true;
            x.until_inst = r->until;
        }
        else if (r->until_kind == ICAL_UNTIL_LOCAL)
        {
            x.until_inst_set = true;
            x.until_inst = ical_zone_local_to_utc(zone, r->until);
        }
        if (ical_rrule_generate(r, sday, x.lo_day, c->scratch, SCRATCH_DAYS, expand_cb, &x) == ICAL_GEN_LIMIT)
        {
            c->st->skipped_series++;
            if (c->skip_logs++ < MAX_SKIP_LOGS)
                logf_(c, "a rule never ends or never matches: expansion stopped");
        }
    }
    else
        expand_cb(&x, sday);                /* DTSTART is the first instance of an RDATE-only series */

    for (size_t i = 0; i < c->nrd; i++)
    {
        const int64_t start = c->rd[i].v;
        const int64_t end = all_day ? ical_zone_local_to_utc(zone, (ical_floor_div(start, 86400) + ndays) * 86400)
                                    : start + dur;
        consider(c, ev, start, end, all_day, ical_floor_div(start + ical_zone_offset_at(zone, start), 86400));
    }
}

/* ------------------------------------------------------------------ entry */

static void free_ctx(ctx_t *c)
{
    free(c->ov);
    free(c->ex);
    free(c->rd);
    free(c);
}

ical_status_t ical_parse(char *feed, size_t len, const ical_options_t *opt,
                         ical_event_t *out, size_t max_out, size_t *out_count, ical_stats_t *stats)
{
    if (feed == NULL || opt == NULL || out == NULL || out_count == NULL || max_out == 0 || opt->window_end <= opt->now)
        return ICAL_ERR_ARG;
    *out_count = 0;
    ical_stats_t local;
    if (stats == NULL)
        stats = &local;
    memset(stats, 0, sizeof(*stats));

    ctx_t *c = calloc(1, sizeof(*c));
    if (c == NULL)
        return ICAL_ERR_NOMEM;
    c->opt = opt;
    c->st = stats;
    c->out = out;
    c->max_out = max_out;

    c->utc_zone.kind = ICAL_ZONE_UTC;
    c->board = &c->utc_zone;
    if (opt->board_tz != NULL && opt->board_tz[0] != '\0')
    {
        if (ical_posix_parse(opt->board_tz, &c->board_zone.posix))
        {
            c->board_zone.kind = ICAL_ZONE_POSIX;
            c->board = &c->board_zone;
        }
        else
            logf_(c, "the zone of the board is not a POSIX string this code reads: UTC is used");
    }

    c->lines = feed;
    c->lines_end = unfold(feed, len);
    for (char *l = c->lines; l < c->lines_end;)
    {
        const size_t n = strlen(l);
        if (line_is(l, n, "BEGIN:VCALENDAR"))
            c->has_begin = true;
        else if (line_is(l, n, "END:VCALENDAR"))
            c->has_end = true;
        l += n + 1;
    }
    if (!c->has_begin)
    {
        free_ctx(c);
        return ICAL_ERR_NOT_ICAL;
    }

    /* 1: zones */
    for (char *l = c->lines; l < c->lines_end;)
    {
        const size_t n = strlen(l);
        char *line = l;
        l += n + 1;
        if (!line_is(line, n, "BEGIN:VTIMEZONE"))
            continue;
        char *e = l;
        while (e < c->lines_end && !line_is(e, strlen(e), "END:VTIMEZONE"))
            e += strlen(e) + 1;
        parse_vtimezone(c, l, e);
        l = e < c->lines_end ? e + strlen(e) + 1 : e;
    }

    /* 2: occurrences that were moved or changed */
    collect_overrides(c);
    if (c->ov_overflow)
    {
        logf_(c, "more modified occurrences than the %d kept: feed refused", MAX_OVERRIDES);
        free_ctx(c);
        return ICAL_ERR_LIMIT;
    }

    /* 3: the events */
    char *cursor = c->lines, *first, *end;
    while (next_vevent(c, &cursor, &first, &end))
    {
        parse_vevent(c, first, end, true);
        process_vevent(c);
    }

    stats->complete = c->has_end && !c->truncated_block;
    *out_count = c->nout;

    if (stats->unknown_tzid)
        logf_(c, "%u date-time(s) with a TZID that has no VTIMEZONE in the feed (first: %.*s): read in the board zone",
                (unsigned)stats->unknown_tzid, (int)(c->first_unknown_tzid_len > 40 ? 40 : c->first_unknown_tzid_len),
                c->first_unknown_tzid ? c->first_unknown_tzid : "");
    logf_(c, "%u event(s) read, %u recurring, %u changed occurrence(s), %u zone(s), %u cancelled, %u unreadable, "
            "%u series left out, %u on in the window", (unsigned)stats->vevents, (unsigned)stats->recurring,
            (unsigned)stats->overrides, (unsigned)stats->zones, (unsigned)stats->cancelled, (unsigned)stats->invalid,
            (unsigned)stats->skipped_series, (unsigned)stats->in_window);

    const ical_status_t st = stats->complete ? ICAL_OK : ICAL_ERR_TRUNCATED;
    free_ctx(c);
    return st;
}
