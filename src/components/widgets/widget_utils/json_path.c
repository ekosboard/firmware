#include "json_path.h"
#include <stdint.h>
#include <string.h>

/* See json_path.h. One pass, an explicit stack (no recursion: the stack of the task that runs an update is short). */

/* ------------------------------------------------------------------------------------------------ the path */

static bool is_blank(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool jp_path_parse(const char *s, jp_path_t *out)
{
    out->count = 0;
    if (s == NULL)
        return true;
    while (is_blank(*s))
        s++;
    const char *end = s + strlen(s);
    while (end > s && is_blank(end[-1]))
        end--;

    if (s < end && *s == '$')
    {
        s++;
        if (s < end && *s == '.')
        {
            s++;
            if (s == end)
                return false;           /* "$." */
        }
        else if (s < end && *s != '[')
            return false;               /* "$a" */
    }

    bool need_key = false;              /* a '.' was read: a key has to follow */
    while (s < end)
    {
        if (out->count >= JP_MAX_STEPS)
            return false;
        jp_step_t *st = &out->step[out->count];
        if (*s == '[')
        {
            s++;
            unsigned long n = 0;
            const char *d = s;
            while (s < end && *s >= '0' && *s <= '9')
            {
                if (s - d >= 9)
                    return false;       /* an index of more than 9 digits: no document has such an array */
                n = n * 10 + (unsigned long)(*s - '0');
                s++;
            }
            if (s == d || s >= end || *s != ']')
                return false;
            s++;
            st->key = NULL;
            st->key_len = 0;
            st->index = n;
            st->is_index = true;
            out->count++;
            need_key = false;
            if (s < end && *s != '.' && *s != '[')
                return false;           /* "a[0]b" */
            if (s < end && *s == '.')
            {
                s++;
                need_key = true;
            }
            continue;
        }
        const char *k = s;
        while (s < end && *s != '.' && *s != '[' && *s != ']')
            s++;
        if (s == k || (s < end && *s == ']'))
            return false;               /* an empty key ("a..b", ".a"), or a stray ']' */
        st->key = k;
        st->key_len = (size_t)(s - k);
        st->index = 0;
        st->is_index = false;
        out->count++;
        need_key = false;
        if (s < end && *s == '.')
        {
            s++;
            need_key = true;
        }
    }
    return !need_key;                   /* "a." */
}

/* ------------------------------------------------------------------------------------------------ the scanner */

bool jp_is_number(const char *s, size_t len)
{
    size_t i = 0;
    if (i < len && s[i] == '-')
        i++;
    if (i >= len)
        return false;
    if (s[i] == '0')
        i++;
    else if (s[i] >= '1' && s[i] <= '9')
        while (i < len && s[i] >= '0' && s[i] <= '9')
            i++;
    else
        return false;
    if (i < len && s[i] == '.')
    {
        i++;
        const size_t d = i;
        while (i < len && s[i] >= '0' && s[i] <= '9')
            i++;
        if (i == d)
            return false;
    }
    if (i < len && (s[i] == 'e' || s[i] == 'E'))
    {
        i++;
        if (i < len && (s[i] == '+' || s[i] == '-'))
            i++;
        const size_t d = i;
        while (i < len && s[i] >= '0' && s[i] <= '9')
            i++;
        if (i == d)
            return false;
    }
    return i == len;
}

void jp_utf8_trim_end(const char *s, size_t *len)
{
    const size_t n = *len;
    if (n == 0)
        return;
    size_t i = n;                       /* s[i - 1] is the candidate lead byte: up to 3 continuation bytes behind the end */
    while (i > 0 && n - i < 3 && ((unsigned char)s[i - 1] & 0xC0) == 0x80)
        i--;
    if (i == 0)
    {
        *len = 0;                       /* nothing but continuation bytes */
        return;
    }
    const unsigned char lead = (unsigned char)s[i - 1];
    if (lead < 0xC0)
        return;                         /* ASCII (complete), or a stray byte that no rule can complete: left alone */
    const size_t want = lead >= 0xF0 ? 4 : (lead >= 0xE0 ? 3 : 2);
    if (n - (i - 1) < want)
        *len = i - 1;                   /* the last character is cut short: drop it */
}

typedef struct {
    const unsigned char *p;
    const unsigned char *end;
} scan_t;

typedef struct {
    bool        is_obj;
    bool        onpath;                 /* this container is on the path and its children are compared with step[depth] */
    uint32_t    index;                  /* arrays: the index of the element being read */
} frame_t;

static void skip_ws(scan_t *s)
{
    while (s->p < s->end && (*s->p == ' ' || *s->p == '\t' || *s->p == '\n' || *s->p == '\r'))
        s->p++;
}

static int hex4(const unsigned char *p)
{
    int v = 0;
    for (int i = 0; i < 4; i++)
    {
        const unsigned char c = p[i];
        int d;
        if (c >= '0' && c <= '9')
            d = c - '0';
        else if (c >= 'a' && c <= 'f')
            d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F')
            d = c - 'A' + 10;
        else
            return -1;
        v = v * 16 + d;
    }
    return v;
}

typedef struct {
    char   *buf;                        /* NULL: only check */
    size_t  cap;                        /* bytes, with the NUL */
    size_t  n;
    bool    cut;
} sink_t;

static void sink_put(sink_t *k, const char *bytes, size_t n)
{
    if (k->buf == NULL)
        return;
    if (k->n + n + 1 > k->cap)
    {
        k->cut = true;
        return;
    }
    memcpy(k->buf + k->n, bytes, n);
    k->n += n;
}

static void sink_put_cp(sink_t *k, uint32_t cp)
{
    char b[4];
    size_t n;
    if (cp < 0x80)
    {
        b[0] = (char)cp;
        n = 1;
    }
    else if (cp < 0x800)
    {
        b[0] = (char)(0xC0 | (cp >> 6));
        b[1] = (char)(0x80 | (cp & 0x3F));
        n = 2;
    }
    else if (cp < 0x10000)
    {
        b[0] = (char)(0xE0 | (cp >> 12));
        b[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        b[2] = (char)(0x80 | (cp & 0x3F));
        n = 3;
    }
    else
    {
        b[0] = (char)(0xF0 | (cp >> 18));
        b[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        b[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        b[3] = (char)(0x80 | (cp & 0x3F));
        n = 4;
    }
    sink_put(k, b, n);
}

/* s->p is on the opening quote. Reads to the closing one, decoding into the sink. False: not a JSON string. */
static bool scan_string(scan_t *s, sink_t *k)
{
    s->p++;
    for (;;)
    {
        if (s->p >= s->end)
            return false;
        const unsigned char c = *s->p;
        if (c == '"')
        {
            s->p++;
            return true;
        }
        if (c < 0x20)
            return false;               /* a raw control character is not allowed in a string */
        if (c != '\\')
        {
            sink_put(k, (const char *)s->p, 1);
            s->p++;
            continue;
        }
        s->p++;
        if (s->p >= s->end)
            return false;
        const unsigned char e = *s->p++;
        switch (e)
        {
            case '"':  sink_put(k, "\"", 1); break;
            case '\\': sink_put(k, "\\", 1); break;
            case '/':  sink_put(k, "/", 1); break;
            case 'b':  sink_put(k, "\b", 1); break;
            case 'f':  sink_put(k, "\f", 1); break;
            case 'n':  sink_put(k, "\n", 1); break;
            case 'r':  sink_put(k, "\r", 1); break;
            case 't':  sink_put(k, "\t", 1); break;
            case 'u':
            {
                if (s->end - s->p < 4)
                    return false;
                int cp = hex4(s->p);
                if (cp < 0)
                    return false;
                s->p += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF)
                {
                    int lo = -1;
                    if (s->end - s->p >= 6 && s->p[0] == '\\' && s->p[1] == 'u')
                        lo = hex4(s->p + 2);
                    if (lo >= 0xDC00 && lo <= 0xDFFF)
                    {
                        s->p += 6;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    else
                        cp = 0xFFFD;    /* a lone high surrogate */
                }
                else if (cp >= 0xDC00 && cp <= 0xDFFF)
                    cp = 0xFFFD;        /* a lone low surrogate */
                else if (cp == 0)
                    cp = ' ';           /* a NUL would end the text */
                sink_put_cp(k, (uint32_t)cp);
                break;
            }
            default:
                return false;
        }
    }
}

/* s->p is on the first character of a number: reads it as the grammar says. */
static bool scan_number(scan_t *s, const unsigned char **from, size_t *len)
{
    const unsigned char *a = s->p;
    const unsigned char *p = a;
    const unsigned char *end = s->end;
    if (p < end && *p == '-')
        p++;
    if (p >= end)
        return false;
    if (*p == '0')
        p++;
    else if (*p >= '1' && *p <= '9')
        while (p < end && *p >= '0' && *p <= '9')
            p++;
    else
        return false;
    if (p < end && *p == '.')
    {
        p++;
        const unsigned char *d = p;
        while (p < end && *p >= '0' && *p <= '9')
            p++;
        if (p == d)
            return false;
    }
    if (p < end && (*p == 'e' || *p == 'E'))
    {
        p++;
        if (p < end && (*p == '+' || *p == '-'))
            p++;
        const unsigned char *d = p;
        while (p < end && *p >= '0' && *p <= '9')
            p++;
        if (p == d)
            return false;
    }
    *from = a;
    *len = (size_t)(p - a);
    s->p = p;
    return true;
}

static bool scan_literal(scan_t *s, const char *word)
{
    const size_t n = strlen(word);
    if ((size_t)(s->end - s->p) < n || memcmp(s->p, word, n) != 0)
        return false;
    s->p += n;
    return true;
}

static bool index_matches(const frame_t *f, const jp_path_t *path, size_t depth, bool found)
{
    return f->onpath && !found && path->step[depth].is_index && path->step[depth].index == f->index;
}

typedef enum { ST_VALUE, ST_KEY, ST_AFTER, ST_END } state_t;

jp_result_t jp_extract(const char *doc, size_t len, const jp_path_t *path, jp_value_t *out)
{
    if (doc == NULL || path == NULL)
        return JP_NOT_JSON;

    frame_t st[JP_MAX_DEPTH];
    size_t depth = 0;
    bool found = false;
    bool onpath = true;                 /* the value to read next is on the path */
    jp_value_t *val_p = out;             /* written as the value is met: the caller's, not a copy on the stack */
    memset(val_p, 0, sizeof(*val_p));

    scan_t s = { (const unsigned char *)doc, (const unsigned char *)doc + len };
    if (len >= 3 && s.p[0] == 0xEF && s.p[1] == 0xBB && s.p[2] == 0xBF)
        s.p += 3;

    state_t state = ST_VALUE;
    for (;;)
    {
        switch (state)
        {
            case ST_VALUE:
            {
                skip_ws(&s);
                if (s.p >= s.end)
                    return JP_NOT_JSON;
                const unsigned char c = *s.p;
                const bool target = onpath && depth == path->count;     /* onpath is already false once found */

                if (c == '{' || c == '[')
                {
                    if (depth >= JP_MAX_DEPTH)
                        return JP_TOO_DEEP;
                    st[depth].is_obj = (c == '{');
                    st[depth].onpath = onpath && depth < path->count;
                    st[depth].index = 0;
                    if (target)
                    {
                        val_p->type = (c == '{') ? JP_OBJECT : JP_ARRAY;
                        found = true;
                    }
                    depth++;
                    s.p++;
                    skip_ws(&s);
                    if (s.p >= s.end)
                        return JP_NOT_JSON;
                    if (*s.p == (c == '{' ? '}' : ']'))
                    {
                        s.p++;
                        depth--;
                        state = ST_AFTER;
                    }
                    else if (c == '{')
                        state = ST_KEY;
                    else
                    {
                        onpath = index_matches(&st[depth - 1], path, depth - 1, found);
                        state = ST_VALUE;
                    }
                    break;
                }
                if (c == '"')
                {
                    sink_t k = { target ? val_p->text : NULL, sizeof(val_p->text), 0, false };
                    if (!scan_string(&s, &k))
                        return JP_NOT_JSON;
                    if (target)
                    {
                        jp_utf8_trim_end(val_p->text, &k.n);
                        val_p->text[k.n] = '\0';
                        val_p->type = JP_STRING;
                        val_p->truncated = k.cut;
                        found = true;
                    }
                }
                else if (c == 't' || c == 'f' || c == 'n')
                {
                    const char *word = c == 't' ? "true" : (c == 'f' ? "false" : "null");
                    if (!scan_literal(&s, word))
                        return JP_NOT_JSON;
                    if (target)
                    {
                        val_p->type = c == 'n' ? JP_NULL : JP_BOOL;
                        val_p->boolean = (c == 't');
                        found = true;
                    }
                }
                else
                {
                    const unsigned char *from;
                    size_t n;
                    if (!scan_number(&s, &from, &n))
                        return JP_NOT_JSON;
                    if (target)
                    {
                        val_p->type = JP_NUMBER;
                        if (n <= JP_NUMBER_MAX)
                        {
                            memcpy(val_p->number, from, n);
                            val_p->number[n] = '\0';
                        }
                        else
                            val_p->number_too_long = true;
                        found = true;
                    }
                }
                state = ST_AFTER;
                break;
            }

            case ST_KEY:
            {
                skip_ws(&s);
                if (s.p >= s.end || *s.p != '"')
                    return JP_NOT_JSON;
                char key[JP_KEY_MAX + 1];
                sink_t k = { key, sizeof(key), 0, false };
                if (!scan_string(&s, &k))
                    return JP_NOT_JSON;
                skip_ws(&s);
                if (s.p >= s.end || *s.p != ':')
                    return JP_NOT_JSON;
                s.p++;
                const frame_t *f = &st[depth - 1];
                onpath = false;
                if (f->onpath && !found && !k.cut)      /* f->onpath: depth - 1 is a step of the path */
                {
                    const jp_step_t *step = &path->step[depth - 1];
                    onpath = !step->is_index && step->key_len == k.n && memcmp(step->key, key, k.n) == 0;
                }
                state = ST_VALUE;
                break;
            }

            case ST_AFTER:
            {
                if (depth == 0)
                {
                    state = ST_END;
                    break;
                }
                skip_ws(&s);
                if (s.p >= s.end)
                    return JP_NOT_JSON;
                frame_t *f = &st[depth - 1];
                const unsigned char c = *s.p;
                if (c == ',')
                {
                    s.p++;
                    if (f->is_obj)
                        state = ST_KEY;
                    else
                    {
                        f->index++;
                        onpath = index_matches(f, path, depth - 1, found);
                        state = ST_VALUE;
                    }
                }
                else if (c == (f->is_obj ? '}' : ']'))
                {
                    s.p++;
                    depth--;
                }
                else
                    return JP_NOT_JSON;
                break;
            }

            case ST_END:
                skip_ws(&s);
                if (s.p != s.end)
                    return JP_NOT_JSON;
                return found ? JP_FOUND : JP_NOT_FOUND;
        }
    }
}
