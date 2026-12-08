#ifndef ICS_TO_CALDAV_H
#define ICS_TO_CALDAV_H

/* Test helper: a calendar in .ics form carried the way a CalDAV server carries it, as a multistatus answer to a REPORT.
 * It is cut into calendar objects (each with the header of the calendar, ALL its VTIMEZONE and its VEVENTs, as the servers
 * do), one <response> per object.
 *   mode 0: one object per UID (the standard: a series and its modified occurrences together);
 *   mode 1: one object per VEVENT (a server that splits them: the reader must put them together by UID).
 *   style 0: <![CDATA[ ... ]]>, lines ended by LF, the default namespace (iCloud);
 *   style 1: escaped text, every line ended by &#13; and a newline, prefixes d: and cal: (Nextcloud / SabreDAV).
 * Returns a malloc'd NUL-ended string. Included by test_caldav.c and by the widget tests. */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char *p; size_t n, cap; } sbuf_t;

static void sb_add(sbuf_t *b, const char *s, size_t n)
{
    if (b->n + n + 1 > b->cap)
    {
        b->cap = (b->n + n + 1) * 2;
        b->p = realloc(b->p, b->cap);
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = '\0';
}

static void sb_str(sbuf_t *b, const char *s) { sb_add(b, s, strlen(s)); }

typedef struct { const char *s; size_t n; } line_t;

static bool line_eq(const line_t *l, const char *lit) { return l->n == strlen(lit) && memcmp(l->s, lit, l->n) == 0; }
static bool line_starts_with(const line_t *l, const char *lit) { return l->n >= strlen(lit) && memcmp(l->s, lit, strlen(lit)) == 0; }

typedef struct { size_t first, last; char uid[200]; } range_t;

/* style 0: <![CDATA[ ... ]]> with LF; style 1: escaped, every line ended by &#13; and a newline.
 * mode 0: one object per UID (the standard); mode 1: one object per VEVENT (a server that splits a series and its changes). */
static char *to_multistatus(const char *ics, int mode, int style)
{
    size_t nl = 0, cap = 64;
    line_t *lines = malloc(cap * sizeof(*lines));
    for (const char *p = ics; *p;)
    {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        size_t m = n;
        if (m > 0 && p[m - 1] == '\r')
            m--;
        if (nl == cap)
            lines = realloc(lines, (cap *= 2) * sizeof(*lines));
        lines[nl].s = p;
        lines[nl++].n = m;
        p += n + (e ? 1 : 0);
    }

    size_t header_end = nl;
    for (size_t i = 0; i < nl; i++)
        if (line_eq(&lines[i], "BEGIN:VTIMEZONE") || line_eq(&lines[i], "BEGIN:VEVENT"))
        {
            header_end = i;
            break;
        }
    range_t tz[32], ev[256];
    size_t ntz = 0, nev = 0;
    for (size_t i = header_end; i < nl; i++)
    {
        if (line_eq(&lines[i], "BEGIN:VTIMEZONE") || line_eq(&lines[i], "BEGIN:VEVENT"))
        {
            const bool is_tz = line_eq(&lines[i], "BEGIN:VTIMEZONE");
            const char *end = is_tz ? "END:VTIMEZONE" : "END:VEVENT";
            size_t j = i;
            while (j < nl && !line_eq(&lines[j], end))
                j++;
            if (j >= nl)
                break;
            range_t r = { i, j, "" };
            if (!is_tz)
                for (size_t k = i; k <= j; k++)
                    if (line_starts_with(&lines[k], "UID:"))
                    {
                        snprintf(r.uid, sizeof(r.uid), "%.*s", (int)lines[k].n, lines[k].s);
                        break;
                    }
            if (is_tz)
                tz[ntz++] = r;
            else
                ev[nev++] = r;
            i = j;
        }
    }

    sbuf_t out = { 0 };
    sb_str(&out, style ? "<?xml version=\"1.0\"?>\n<d:multistatus xmlns:d=\"DAV:\" xmlns:cal=\"urn:ietf:params:xml:ns:caldav\">\n"
                       : "<?xml version='1.0' encoding='UTF-8'?>\n<multistatus xmlns='DAV:'>\n");

    bool done[256] = { false };
    int object = 0;
    for (size_t g = 0; g < nev; g++)
    {
        if (done[g])
            continue;
        done[g] = true;
        size_t members[256], nm = 0;
        members[nm++] = g;
        if (mode == 0 && ev[g].uid[0] != '\0')
            for (size_t h = g + 1; h < nev; h++)
                if (!done[h] && strcmp(ev[h].uid, ev[g].uid) == 0)
                {
                    done[h] = true;
                    members[nm++] = h;
                }

        char head[256];
        snprintf(head, sizeof(head), "<%sresponse><%shref>/cal/%d.ics</%shref><%spropstat><%sprop><%sgetetag>\"%d\"</%sgetetag>",
                style ? "d:" : "", style ? "d:" : "", object, style ? "d:" : "", style ? "d:" : "", style ? "d:" : "",
                style ? "d:" : "", object, style ? "d:" : "");
        sb_str(&out, head);
        sb_str(&out, style ? "<cal:calendar-data>" : "<calendar-data xmlns='urn:ietf:params:xml:ns:caldav'><![CDATA[");
        object++;

        /* the lines of this object, in order: header, zones, events, end */
        size_t order[4096], no = 0;
        for (size_t i = 0; i < header_end; i++)
            order[no++] = i;
        for (size_t z = 0; z < ntz; z++)
            for (size_t i = tz[z].first; i <= tz[z].last; i++)
                order[no++] = i;
        for (size_t m = 0; m < nm; m++)
            for (size_t i = ev[members[m]].first; i <= ev[members[m]].last; i++)
                order[no++] = i;
        for (size_t k = 0; k < no; k++)
        {
            const line_t *l = &lines[order[k]];
            if (style)
            {
                for (size_t c = 0; c < l->n; c++)
                {
                    if (l->s[c] == '&') sb_str(&out, "&amp;");
                    else if (l->s[c] == '<') sb_str(&out, "&lt;");
                    else if (l->s[c] == '>') sb_str(&out, "&gt;");
                    else sb_add(&out, l->s + c, 1);
                }
                sb_str(&out, "&#13;\n");
            }
            else
            {
                sb_add(&out, l->s, l->n);
                sb_str(&out, "\n");
            }
        }
        sb_str(&out, style ? "END:VCALENDAR&#13;\n</cal:calendar-data>" : "END:VCALENDAR\n]]></calendar-data>");
        snprintf(head, sizeof(head), "</%sprop><%sstatus>HTTP/1.1 200 OK</%sstatus></%spropstat></%sresponse>\n",
                style ? "d:" : "", style ? "d:" : "", style ? "d:" : "", style ? "d:" : "", style ? "d:" : "");
        sb_str(&out, head);
    }
    sb_str(&out, style ? "</d:multistatus>\n" : "</multistatus>\n");
    free(lines);
    return out.p;
}


#endif
