#include "timezone_posix.h"

#include <ctype.h>
#include <string.h>

#define NAME_MIN    3
#define NAME_MAX_   6

static bool is_letter(char c)   { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
static bool is_digit(char c)    { return c >= '0' && c <= '9'; }

/* A character a zone string can hold at all (first filter, so that a control character or a space gets its own error) */
static bool is_zone_char(char c)
{
    return is_letter(c) || is_digit(c) || c == '+' || c == '-' || c == ',' || c == '.' || c == '/' ||
           c == ':' || c == '<' || c == '>';
}

/* Unsigned decimal of at most max_digits digits, value in [lo, hi]. Advances *p. */
static bool number(const char **p, int max_digits, int lo, int hi, int *out)
{
    const char *s = *p;
    int n = 0, v = 0;
    while (is_digit(*s) && n < max_digits)
    {
        v = v * 10 + (*s - '0');
        s++;
        n++;
    }
    if (n == 0 || is_digit(*s) || v < lo || v > hi)
        return false;
    *p = s;
    *out = v;
    return true;
}

/* hh[:mm[:ss]] in seconds, hh 0 to 24 */
static bool hms(const char **p, int *seconds)
{
    int hh, mm = 0, ss = 0;
    const char *s = *p;
    if (!number(&s, 2, 0, 24, &hh))
        return false;
    if (*s == ':')
    {
        s++;
        if (!number(&s, 2, 0, 59, &mm))
            return false;
        if (*s == ':')
        {
            s++;
            if (!number(&s, 2, 0, 59, &ss))
                return false;
        }
    }
    *p = s;
    *seconds = hh * 3600 + mm * 60 + ss;
    return true;
}

static bool name(const char **p)
{
    const char *s = *p;
    int n = 0;
    if (*s == '<')
    {
        s++;
        while (is_letter(*s) || is_digit(*s) || *s == '+' || *s == '-')
        {
            s++;
            n++;
        }
        if (*s != '>' || n < NAME_MIN || n > NAME_MAX_)
            return false;
        s++;
    }
    else
    {
        while (is_letter(*s))
        {
            s++;
            n++;
        }
        if (n < NAME_MIN || n > NAME_MAX_)
            return false;
    }
    *p = s;
    return true;
}

/* [+-]hh[:mm[:ss]], POSIX sign (west positive) */
static bool offset(const char **p, int *seconds)
{
    const char *s = *p;
    int sign = 1, v;
    if (*s == '+' || *s == '-')
    {
        sign = (*s == '-') ? -1 : 1;
        s++;
    }
    if (!hms(&s, &v))
        return false;
    *p = s;
    *seconds = sign * v;
    return true;
}

static bool rule(const char **p)
{
    const char *s = *p;
    int a, b, c;

    if (*s == 'M')
    {
        s++;
        if (!number(&s, 2, 1, 12, &a) || *s++ != '.' || !number(&s, 1, 1, 5, &b) || *s++ != '.' ||
                !number(&s, 1, 0, 6, &c))
            return false;
    }
    else if (*s == 'J')
    {
        s++;
        if (!number(&s, 3, 1, 365, &a))
            return false;
    }
    else if (!number(&s, 3, 0, 365, &a))
    {
        return false;
    }

    if (*s == '/')
    {
        int t;
        s++;
        if (!hms(&s, &t))
            return false;
    }
    *p = s;
    return true;
}

tz_check_t tz_posix_check(const char *str, tz_posix_info_t *info)
{
    if (str == NULL || str[0] == '\0')
        return TZ_ERR_EMPTY;
    size_t len = strlen(str);
    if (len > TZ_POSIX_MAX_LEN)
        return TZ_ERR_TOO_LONG;
    for (size_t i = 0; i < len; i++)
        if (!is_zone_char(str[i]))
            return TZ_ERR_CHARS;

    const char *s = str;
    int std_off;
    bool has_dst = false;

    if (!name(&s) || !offset(&s, &std_off))
        return TZ_ERR_SYNTAX;

    if (*s != '\0')
    {
        int dst_off;
        has_dst = true;
        if (!name(&s))
            return TZ_ERR_SYNTAX;
        if (*s != ',' && !offset(&s, &dst_off))
            return TZ_ERR_SYNTAX;
        if (*s++ != ',' || !rule(&s) || *s++ != ',' || !rule(&s))
            return TZ_ERR_SYNTAX;
        if (*s != '\0')
            return TZ_ERR_SYNTAX;
    }

    if (info != NULL)
    {
        info->utc_offset_s = -std_off;
        info->has_dst = has_dst;
    }
    return TZ_OK;
}

bool tz_iana_check(const char *s)
{
    if (s == NULL)
        return false;
    size_t len = strlen(s);
    if (len < 1 || len > TZ_IANA_MAX_LEN || s[0] == '/' || s[len - 1] == '/')
        return false;
    for (size_t i = 0; i < len; i++)
    {
        char c = s[i];
        if (!(is_letter(c) || is_digit(c) || c == '_' || c == '+' || c == '-' || c == '/'))
            return false;
        if (c == '/' && s[i + 1] == '/')
            return false;
    }
    return true;
}

const char *tz_check_str(tz_check_t r)
{
    switch (r)
    {
        case TZ_OK:             return "ok";
        case TZ_ERR_EMPTY:      return "posix_tz must be a non-empty string";
        case TZ_ERR_TOO_LONG:   return "posix_tz is longer than 63 bytes";
        case TZ_ERR_CHARS:      return "posix_tz holds a character that no POSIX TZ string has";
        case TZ_ERR_IANA:       return "iana_tz must be 1 to 40 characters of A-Za-z0-9_+-/";
        case TZ_ERR_SYNTAX:     return "posix_tz is not a POSIX TZ string (for example CET-1CEST,M3.5.0,M10.5.0/3)";
    }
    return "?";
}
