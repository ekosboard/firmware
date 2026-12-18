#include "json_path.h"
#include "cJSON.h"
#include <string.h>

/* See json_path.h. */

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

/* ------------------------------------------------------------------------------------------------ the document */

size_t jp_memory_bound(size_t len)
{
    return len * JP_BYTES_PER_DOC_BYTE + JP_SLACK;
}

static bool hex4(const char *p, unsigned *v)
{
    unsigned r = 0;
    for (int i = 0; i < 4; i++)
    {
        const char c = p[i];
        r <<= 4;
        if (c >= '0' && c <= '9')
            r |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f')
            r |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            r |= (unsigned)(c - 'A' + 10);
        else
            return false;
    }
    *v = r;
    return true;
}

/* One pass over the document, before cJSON, without a tree. It
 *  - counts the nesting: a '[' or '{' outside of a string opens a level (more than JP_MAX_DEPTH: JP_TOO_DEEP);
 *  - refuses what cJSON lets through and RFC 8259 does not, in strings and between the tokens: a control character, a \u that
 *    is not followed by four hex digits (cJSON reads it as \u0000);
 *  - rewrites in place, with the same length, the two escapes that cJSON would turn into a failure or a cut text: a lone
 *    surrogate \uD800..\uDFFF becomes \uFFFD (what a reader of text shows for it), \u0000 becomes \u0020 (cJSON ends a string
 *    at a NUL);
 * whether the document is JSON is for cJSON to say. */
static jp_result_t lexical_pass(char *doc, size_t len)
{
    size_t depth = 0;
    bool in_string = false;
    for (size_t i = 0; i < len; i++)
    {
        const unsigned char c = (unsigned char)doc[i];
        if (!in_string)
        {
            if (c == '"')
                in_string = true;
            else if (c == '[' || c == '{')
            {
                if (++depth > JP_MAX_DEPTH)
                    return JP_TOO_DEEP;
            }
            else if (c == ']' || c == '}')
            {
                if (depth > 0)
                    depth--;
            }
            else if (c < 0x20 && c != '\t' && c != '\n' && c != '\r')
                return JP_NOT_JSON;
        }
        else if (c == '"')
            in_string = false;
        else if (c < 0x20)
            return JP_NOT_JSON;
        else if (c == '\\')
        {
            if (++i >= len)
                return JP_NOT_JSON;
            if (doc[i] != 'u')
                continue;               /* the other escapes: cJSON checks them */
            unsigned u;
            if (i + 4 >= len || !hex4(doc + i + 1, &u))
                return JP_NOT_JSON;
            if (u == 0)
                memcpy(doc + i + 1, "0020", 4);
            else if (u >= 0xD800 && u <= 0xDBFF)
            {
                unsigned low;
                if (i + 10 < len && doc[i + 5] == '\\' && doc[i + 6] == 'u' && hex4(doc + i + 7, &low) && low >= 0xDC00 && low <= 0xDFFF)
                {
                    i += 6;             /* a pair: the second escape is read here, its digits are skipped below */
                    i += 4;
                    continue;
                }
                memcpy(doc + i + 1, "FFFD", 4);
            }
            else if (u >= 0xDC00 && u <= 0xDFFF)
                memcpy(doc + i + 1, "FFFD", 4);
            i += 4;
        }
    }
    return JP_FOUND;
}

jp_result_t jp_parse(char *doc, size_t len, jp_free_fn free_memory, jp_doc_t **out)
{
    if (out == NULL)
        return JP_NOT_JSON;
    *out = NULL;
    if (doc == NULL || len == 0)
        return JP_NOT_JSON;
    const jp_result_t lex = lexical_pass(doc, len);
    if (lex != JP_FOUND)
        return lex;
    const size_t need = jp_memory_bound(len);
    if (free_memory != NULL && free_memory() < need)
        return JP_NO_MEMORY;

    const char *end = NULL;
    cJSON *tree = cJSON_ParseWithLengthOpts(doc, len, &end, false);
    if (tree == NULL)
        return (free_memory != NULL && free_memory() < need) ? JP_NO_MEMORY : JP_NOT_JSON;
    /* nothing may follow the value but blanks */
    const char *stop = doc + len;
    while (end != NULL && end < stop && (*end == ' ' || *end == '\t' || *end == '\n' || *end == '\r'))
        end++;
    if (end == NULL || end != stop)
    {
        cJSON_Delete(tree);
        return JP_NOT_JSON;
    }
    *out = (jp_doc_t *)tree;
    return JP_FOUND;
}

void jp_free(jp_doc_t *doc)
{
    cJSON_Delete((cJSON *)doc);
}

/* ------------------------------------------------------------------------------------------------ the walk */

static const cJSON *step_into(const cJSON *node, const jp_step_t *step)
{
    if (step->is_index)
    {
        if (!cJSON_IsArray(node) || step->index > 0x7FFFFFFFul)
            return NULL;
        return cJSON_GetArrayItem(node, (int)step->index);
    }
    char key[JP_KEY_MAX + 1];
    if (!cJSON_IsObject(node) || step->key_len > JP_KEY_MAX)
        return NULL;                    /* a longer key is never compared: as with every reader of this widget */
    memcpy(key, step->key, step->key_len);
    key[step->key_len] = '\0';
    return cJSON_GetObjectItemCaseSensitive(node, key);
}

/* Length of the well-formed UTF-8 character at s (RFC 3629: no overlong form, no surrogate, nothing over U+10FFFF), 0 if there is none. */
static size_t utf8_char(const unsigned char *s)
{
    if (s[0] < 0x80)
        return 1;
    if (s[0] >= 0xC2 && s[0] <= 0xDF && (s[1] & 0xC0) == 0x80)
        return 2;
    if (s[0] >= 0xE0 && s[0] <= 0xEF && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80)
    {
        const unsigned cp = ((unsigned)(s[0] & 0x0F) << 12) | ((unsigned)(s[1] & 0x3F) << 6) | (unsigned)(s[2] & 0x3F);
        return (cp >= 0x800 && (cp < 0xD800 || cp > 0xDFFF)) ? 3 : 0;
    }
    if (s[0] >= 0xF0 && s[0] <= 0xF4 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80)
    {
        const unsigned cp = ((unsigned)(s[0] & 0x07) << 18) | ((unsigned)(s[1] & 0x3F) << 12) | ((unsigned)(s[2] & 0x3F) << 6) | (unsigned)(s[3] & 0x3F);
        return (cp >= 0x10000 && cp <= 0x10FFFF) ? 4 : 0;
    }
    return 0;
}

/* The text of a string value: bytes that are not well-formed UTF-8 are dropped (the screen never gets them), what is longer than
 * `text` is cut after a whole character and says so. */
static void copy_string(const char *s, jp_value_t *out)
{
    size_t n = 0;
    while (*s != '\0')
    {
        const size_t k = utf8_char((const unsigned char *)s);   /* a NUL stops the string: the bytes after it are not read */
        if (k == 0)
        {
            s++;
            continue;
        }
        if (n + k >= sizeof(out->text))
        {
            out->truncated = true;
            break;
        }
        memcpy(out->text + n, s, k);
        n += k;
        s += k;
    }
    out->text[n] = '\0';
}

jp_result_t jp_extract(const jp_doc_t *doc, const jp_path_t *path, jp_value_t *out)
{
    memset(out, 0, sizeof(*out));
    const cJSON *node = (const cJSON *)doc;
    for (size_t i = 0; i < path->count && node != NULL; i++)
        node = step_into(node, &path->step[i]);
    if (node == NULL)
        return JP_NOT_FOUND;

    if (cJSON_IsNull(node))
        out->type = JP_NULL;
    else if (cJSON_IsBool(node))
    {
        out->type = JP_BOOL;
        out->boolean = cJSON_IsTrue(node);
    }
    else if (cJSON_IsNumber(node))
    {
        out->type = JP_NUMBER;
        out->number = node->valuedouble;
    }
    else if (cJSON_IsString(node) && node->valuestring != NULL)
    {
        out->type = JP_STRING;
        copy_string(node->valuestring, out);
    }
    else if (cJSON_IsObject(node))
        out->type = JP_OBJECT;
    else if (cJSON_IsArray(node))
        out->type = JP_ARRAY;
    else
        return JP_NOT_FOUND;
    return JP_FOUND;
}
