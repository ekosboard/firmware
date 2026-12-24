#include "time_format.h"

#include <stdio.h>
#include <string.h>

#define NBSP "\xC2\xA0"

static int s_current = TIME_FORMAT_24H;     /* accessed with the __atomic builtins */

bool time_format_parse(const char *s, time_format_t *out)
{
    if (s == NULL)
        return false;
    if (strcmp(s, TIME_FORMAT_STR_24H) == 0)
    {
        if (out != NULL)
            *out = TIME_FORMAT_24H;
        return true;
    }
    if (strcmp(s, TIME_FORMAT_STR_12H) == 0)
    {
        if (out != NULL)
            *out = TIME_FORMAT_12H;
        return true;
    }
    return false;
}

const char *time_format_str(time_format_t f)
{
    return f == TIME_FORMAT_12H ? TIME_FORMAT_STR_12H : TIME_FORMAT_STR_24H;
}

time_format_t time_format_from_stored(const char *s)
{
    time_format_t f = TIME_FORMAT_24H;
    if (!time_format_parse(s, &f))
        return TIME_FORMAT_24H;
    return f;
}

time_format_t time_format_current(void)
{
    return __atomic_load_n(&s_current, __ATOMIC_RELAXED) == TIME_FORMAT_12H ? TIME_FORMAT_12H : TIME_FORMAT_24H;
}

void time_format_set_current(time_format_t f)
{
    __atomic_store_n(&s_current, f == TIME_FORMAT_12H ? TIME_FORMAT_12H : TIME_FORMAT_24H, __ATOMIC_RELAXED);
}

static void put(char *out, size_t n, const char *text)
{
    if (out == NULL || n == 0)
        return;
    size_t len = strlen(text);
    if (len > n - 1)
        len = n - 1;
    memcpy(out, text, len);
    out[len] = '\0';
}

bool time_format_hm_parts(char *digits, size_t dn, char *suffix, size_t sn, int hour, int minute, time_format_t f)
{
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59)
    {
        put(digits, dn, "");
        put(suffix, sn, "");
        return false;
    }

    char d[8];
    const char *s = "";
    if (f == TIME_FORMAT_12H)
    {
        int h12 = hour % 12;
        if (h12 == 0)
            h12 = 12;                       /* midnight and noon are 12, never 0 */
        snprintf(d, sizeof(d), "%d:%02d", h12, minute);
        s = hour < 12 ? "AM" : "PM";
    }
    else
    {
        snprintf(d, sizeof(d), "%02d:%02d", hour, minute);
    }
    put(digits, dn, d);
    put(suffix, sn, s);
    return true;
}

bool time_format_hm(char *out, size_t n, int hour, int minute, time_format_t f)
{
    char d[8], s[4];
    if (!time_format_hm_parts(d, sizeof(d), s, sizeof(s), hour, minute, f))
    {
        put(out, n, "");
        return false;
    }
    char all[32];   /* d and s are short: no truncation here, put() cuts to the caller buffer */
    if (s[0] != '\0')
        snprintf(all, sizeof(all), "%s" NBSP "%s", d, s);
    else
        snprintf(all, sizeof(all), "%s", d);
    put(out, n, all);
    return true;
}

bool time_format_hm_compact(char *out, size_t n, int hour, int minute, time_format_t f)
{
    char d[8], s[4];
    if (!time_format_hm_parts(d, sizeof(d), s, sizeof(s), hour, minute, f))
    {
        put(out, n, "");
        return false;
    }
    char all[32];   /* d and s are short: no truncation here, put() cuts to the caller buffer */
    if (s[0] != '\0')
        snprintf(all, sizeof(all), "%s%c", d, s[0] == 'A' ? 'a' : 'p');
    else
        snprintf(all, sizeof(all), "%s", d);
    put(out, n, all);
    return true;
}
