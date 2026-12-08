/* The answer of a CalDAV REPORT (a WebDAV multistatus, RFC 4918 14.16) down to the iCalendar text of its
 * <calendar-data> elements, in place. See caldav.h. No ESP-IDF call: built on the host by tests/host/run.sh.
 *
 * It is not an XML parser, it is the part of one this answer needs: it finds the elements by local name, skips
 * comments, processing instructions, a DOCTYPE and every other element, and decodes the text of <calendar-data>
 * (character data, CDATA sections, the five predefined entities and numeric references). The text only ever gets
 * shorter (an entity is longer than what it stands for, a CDATA marker is dropped), so the output is written over the
 * input behind the read position: w <= r at every step. */

#include "caldav.h"
#include <string.h>

#define NPOS ((size_t)-1)

static bool is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static bool starts(const char *x, size_t len, size_t i, const char *lit)
{
    const size_t n = strlen(lit);
    return i + n <= len && memcmp(x + i, lit, n) == 0;
}

/* First occurrence of lit at or after `from`, or NPOS. */
static size_t find(const char *x, size_t len, size_t from, const char *lit)
{
    const size_t n = strlen(lit);
    for (size_t i = from; i + n <= len; i++)
    {
        const char *p = memchr(x + i, lit[0], len - n + 1 - i);
        if (p == NULL)
            return NPOS;
        i = (size_t)(p - x);
        if (memcmp(p, lit, n) == 0)
            return i;
    }
    return NPOS;
}

typedef struct {
    const char *name;
    size_t      nlen;
    bool        end_tag;
    bool        self_close;
    size_t      next;               /* index after the '>' */
} tag_t;

/* The tag that starts at x[i] == '<' (not a comment, CDATA section, PI or declaration). false when no '>' follows. */
static bool read_tag(const char *x, size_t len, size_t i, tag_t *t)
{
    size_t p = i + 1;
    t->end_tag = p < len && x[p] == '/';
    if (t->end_tag)
        p++;
    const size_t b = p;
    while (p < len && !is_space(x[p]) && x[p] != '>' && x[p] != '/')
        p++;
    t->name = x + b;
    t->nlen = p - b;
    t->self_close = false;
    char quote = 0;
    for (; p < len; p++)
    {
        const char c = x[p];
        if (quote)
        {
            if (c == quote)
                quote = 0;
        }
        else if (c == '"' || c == '\'')
            quote = c;
        else if (c == '>')
        {
            t->self_close = x[p - 1] == '/';
            t->next = p + 1;
            return true;
        }
    }
    return false;
}

/* tag name without its namespace prefix equals lit */
static bool local_is(const tag_t *t, const char *lit)
{
    const char *n = t->name;
    size_t l = t->nlen;
    const char *colon = memchr(n, ':', l);
    while (colon != NULL)
    {
        l -= (size_t)(colon + 1 - n);
        n = colon + 1;
        colon = memchr(n, ':', l);
    }
    return l == strlen(lit) && memcmp(n, lit, l) == 0;
}

/* An entity or a character reference at x[i] == '&'. Writes what it stands for into out (up to 4 bytes) and returns
 * its length in `used` (how much input it took); returns 0 bytes and used = 1 when it is not one this code reads
 * (the '&' is then kept as it is). */
static size_t entity(const char *x, size_t len, size_t i, char out[4], size_t *used)
{
    size_t semi = i + 1;
    while (semi < len && semi - i <= 10 && x[semi] != ';')
        semi++;
    *used = 1;
    if (semi >= len || x[semi] != ';')
        return 0;
    const char *n = x + i + 1;
    const size_t nl = semi - i - 1;
    *used = nl + 2;
    if (nl == 2 && memcmp(n, "lt", 2) == 0)    { out[0] = '<';  return 1; }
    if (nl == 2 && memcmp(n, "gt", 2) == 0)    { out[0] = '>';  return 1; }
    if (nl == 3 && memcmp(n, "amp", 3) == 0)   { out[0] = '&';  return 1; }
    if (nl == 4 && memcmp(n, "quot", 4) == 0)  { out[0] = '"';  return 1; }
    if (nl == 4 && memcmp(n, "apos", 4) == 0)  { out[0] = '\''; return 1; }
    if (nl >= 2 && n[0] == '#')
    {
        unsigned long cp = 0;
        bool hex = n[1] == 'x';
        size_t k = hex ? 2 : 1;
        if (k >= nl)
        {
            *used = 1;
            return 0;
        }
        for (; k < nl; k++)
        {
            const char c = n[k];
            unsigned d;
            if (c >= '0' && c <= '9')
                d = (unsigned)(c - '0');
            else if (hex && c >= 'a' && c <= 'f')
                d = (unsigned)(c - 'a' + 10);
            else if (hex && c >= 'A' && c <= 'F')
                d = (unsigned)(c - 'A' + 10);
            else
            {
                *used = 1;
                return 0;
            }
            cp = cp * (hex ? 16 : 10) + d;
            if (cp > 0x10FFFF)
            {
                *used = 1;
                return 0;
            }
        }
        if (cp == 0 || (cp >= 0xD800 && cp <= 0xDFFF))
        {
            *used = 1;
            return 0;
        }
        if (cp < 0x80)
        {
            out[0] = (char)cp;
            return 1;
        }
        if (cp < 0x800)
        {
            out[0] = (char)(0xC0 | (cp >> 6));
            out[1] = (char)(0x80 | (cp & 0x3F));
            return 2;
        }
        if (cp < 0x10000)
        {
            out[0] = (char)(0xE0 | (cp >> 12));
            out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
            out[2] = (char)(0x80 | (cp & 0x3F));
            return 3;
        }
        out[0] = (char)(0xF0 | (cp >> 18));
        out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[3] = (char)(0x80 | (cp & 0x3F));
        return 4;
    }
    *used = 1;
    return 0;
}

/* The content of a <calendar-data> whose start tag ends before x[*pr]: copied, decoded, to x[*pw...], up to and
 * including its end tag. A block gets its leading and trailing blanks cut (a pretty-printed answer indents the text,
 * and a blank at the start of a line is a fold in iCalendar) and a CRLF behind it, so that the next block starts a line. */
static caldav_status_t read_block(char *x, size_t len, size_t *pr, size_t *pw, caldav_extract_stats_t *st)
{
    size_t r = *pr, w = *pw;
    const size_t w0 = w;
    bool started = false;

    for (;;)
    {
        if (r >= len)
            return CALDAV_ERR_TRUNCATED;
        const char c = x[r];
        if (c == '<')
        {
            if (starts(x, len, r, "<![CDATA["))
            {
                const size_t e = find(x, len, r + 9, "]]>");
                if (e == NPOS)
                    return CALDAV_ERR_TRUNCATED;
                const size_t n = e - (r + 9);
                if (n > 0)
                {
                    memmove(x + w, x + r + 9, n);       /* w <= r: the copy goes backwards or stays */
                    w += n;
                    started = true;
                }
                r = e + 3;
                continue;
            }
            if (starts(x, len, r, "<!--") || starts(x, len, r, "<?"))
            {
                const bool comment = x[r + 1] == '!';
                const size_t e = find(x, len, r + (comment ? 4 : 2), comment ? "-->" : "?>");
                if (e == NPOS)
                    return CALDAV_ERR_TRUNCATED;
                r = e + (comment ? 3 : 2);
                continue;
            }
            tag_t t;
            if (!read_tag(x, len, r, &t))
                return CALDAV_ERR_TRUNCATED;
            r = t.next;
            if (t.end_tag && local_is(&t, "calendar-data"))
                break;
            continue;                                   /* any other element in there is not text of the calendar */
        }
        char out[4];
        size_t n = 1, used = 1;
        if (c == '&')
        {
            n = entity(x, len, r, out, &used);
            if (n == 0)
            {
                out[0] = '&';
                n = 1;
            }
        }
        else
            out[0] = c;
        r += used;
        if (!started && n == 1 && is_space(out[0]))
            continue;
        for (size_t k = 0; k < n; k++)
            x[w++] = out[k];
        started = true;
    }

    while (w > w0 && is_space(x[w - 1]))
        w--;
    if (w == w0)
        st->empty++;
    else
    {
        x[w++] = '\r';                                  /* r is behind an end tag of 4 bytes at least: w + 2 <= r */
        x[w++] = '\n';
        st->blocks++;
    }
    *pr = r;
    *pw = w;
    return CALDAV_OK;
}

caldav_status_t caldav_extract_calendars(char *x, size_t len, size_t *out_len, caldav_extract_stats_t *stats)
{
    caldav_extract_stats_t local;
    if (stats == NULL)
        stats = &local;
    memset(stats, 0, sizeof(*stats));
    if (x == NULL || out_len == NULL)
        return CALDAV_ERR_ARG;
    *out_len = 0;

    size_t r = 0, w = 0;
    bool root = false, root_closed = false;

    while (r < len)
    {
        const char *lt = memchr(x + r, '<', len - r);
        if (lt == NULL)
            break;
        r = (size_t)(lt - x);

        if (starts(x, len, r, "<!--") || starts(x, len, r, "<?") || starts(x, len, r, "<![CDATA["))
        {
            const bool comment = x[r + 2] == '-';
            const bool pi = x[r + 1] == '?';
            const size_t skip = comment ? 4 : pi ? 2 : 9;
            const size_t e = find(x, len, r + skip, comment ? "-->" : pi ? "?>" : "]]>");
            if (e == NPOS)
                return root ? CALDAV_ERR_TRUNCATED : CALDAV_ERR_NOT_MULTISTATUS;
            r = e + (comment ? 3 : pi ? 2 : 3);
            continue;
        }
        if (starts(x, len, r, "<!"))                    /* a DOCTYPE */
        {
            const char *gt = memchr(x + r, '>', len - r);
            if (gt == NULL)
                return root ? CALDAV_ERR_TRUNCATED : CALDAV_ERR_NOT_MULTISTATUS;
            r = (size_t)(gt - x) + 1;
            continue;
        }

        tag_t t;
        if (!read_tag(x, len, r, &t))
            return root ? CALDAV_ERR_TRUNCATED : CALDAV_ERR_NOT_MULTISTATUS;
        r = t.next;

        if (!t.end_tag)
        {
            if (local_is(&t, "multistatus"))
            {
                root = true;
                if (t.self_close)
                    root_closed = true;
            }
            else if (local_is(&t, "calendar-data"))
            {
                if (t.self_close)
                    stats->empty++;
                else
                {
                    const caldav_status_t s = read_block(x, len, &r, &w, stats);
                    if (s != CALDAV_OK)
                        return s;
                }
            }
        }
        else if (local_is(&t, "multistatus"))
            root_closed = true;
    }

    if (!root)
        return CALDAV_ERR_NOT_MULTISTATUS;
    if (!root_closed)
        return CALDAV_ERR_TRUNCATED;
    x[w] = '\0';
    *out_len = w;
    return CALDAV_OK;
}

const char *caldav_status_text(caldav_status_t s)
{
    switch (s)
    {
        case CALDAV_OK:                 return "ok";
        case CALDAV_ERR_ARG:            return "bad arguments";
        case CALDAV_ERR_NOT_MULTISTATUS:return "not a CalDAV answer";
        case CALDAV_ERR_TRUNCATED:      return "answer cut short";
        default:                        return "?";
    }
}
