#include "weather_data.h"
#include "cJSON.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ---------------------------------------------------------------------------------------------------------------
 * Texts
 * ------------------------------------------------------------------------------------------------------------- */

const char *weather_status_text(weather_status_t status)
{
    switch (status)
    {
        case WEATHER_OK:            return "";
        case WEATHER_ERR_LOCATION:  return "Check latitude and longitude";
        case WEATHER_ERR_NO_KEY:    return "Enter your API key";
        case WEATHER_ERR_KEY:       return "Check the API key";
        case WEATHER_ERR_NETWORK:   return "Weather server unreachable";
        case WEATHER_ERR_LIMIT:     return "Too many requests";
        case WEATHER_ERR_SERVER:    return "Weather server error";
        case WEATHER_ERR_REPLY:     return "Unexpected reply";
        case WEATHER_ERR_MEMORY:    return "Out of memory";
    }
    return "";
}

weather_status_t weather_status_from_http(int http_status)
{
    if (http_status >= 200 && http_status < 300)
        return WEATHER_OK;
    if (http_status == 401 || http_status == 403)
        return WEATHER_ERR_KEY;
    if (http_status == 429)
        return WEATHER_ERR_LIMIT;
    if (http_status == 400)
        return WEATHER_ERR_LOCATION;
    return WEATHER_ERR_SERVER;
}

/* ---------------------------------------------------------------------------------------------------------------
 * Settings
 * ------------------------------------------------------------------------------------------------------------- */

bool weather_parse_coord(const char *text, double min, double max, double *out)
{
    if (text == NULL || out == NULL)
        return false;

    char buf[32];
    while (isspace((unsigned char)*text))
        text++;
    size_t n = strlen(text);
    while (n > 0 && isspace((unsigned char)text[n - 1]))
        n--;
    if (n == 0 || n >= sizeof(buf))
        return false;
    memcpy(buf, text, n);
    buf[n] = '\0';

    /* A French keyboard types "50,63". strtod() would stop at the comma, and the value would be refused. */
    for (size_t i = 0; i < n; i++)
    {
        if (buf[i] == ',')
            buf[i] = '.';
        /* Only a plain decimal number: strtod() would also take "inf", "nan", "0x1p3" and "1e2". */
        else if (!(isdigit((unsigned char)buf[i]) || buf[i] == '.' || ((buf[i] == '-' || buf[i] == '+') && i == 0)))
            return false;
    }

    char *end = NULL;
    double v = strtod(buf, &end);
    if (end == buf || *end != '\0' || !isfinite(v) || v < min || v > max)
        return false;
    *out = v;
    return true;
}

bool weather_parse_units(const char *text, weather_units_t *out)
{
    *out = WEATHER_UNITS_METRIC;
    if (text == NULL)
        return false;
    if (strcasecmp(text, "metric") == 0)
        return true;
    if (strcasecmp(text, "imperial") == 0)
    {
        *out = WEATHER_UNITS_IMPERIAL;
        return true;
    }
    return false;
}

bool weather_parse_view(const char *text, weather_view_kind_t *out)
{
    *out = WEATHER_VIEW_TODAY;
    if (text == NULL)
        return false;
    if (strcasecmp(text, "today") == 0)
        return true;
    if (strcasecmp(text, "tomorrow") == 0)
    {
        *out = WEATHER_VIEW_TOMORROW;
        return true;
    }
    if (strcasecmp(text, "week") == 0)
    {
        *out = WEATHER_VIEW_WEEK;
        return true;
    }
    return false;
}

bool weather_apikey_plausible(const char *key)
{
    if (key == NULL)
        return false;
    size_t n = strlen(key);
    if (n < 16 || n > 64)
        return false;
    for (size_t i = 0; i < n; i++)
    {
        if (!isalnum((unsigned char)key[i]))
            return false;
    }
    return true;
}

/* ---------------------------------------------------------------------------------------------------------------
 * Request
 * ------------------------------------------------------------------------------------------------------------- */

static const char *units_name(weather_units_t u)
{
    return (u == WEATHER_UNITS_IMPERIAL) ? "imperial" : "metric";
}

/* The only parameters of the request. Everything the user typed went through a parser above, and the numbers are
 * written back by snprintf: no text of the user reaches the URL, except the key, which was checked. */
#define QUERY_FMT   "lat=%.4f&lon=%.4f&units=%s&exclude=minutely,hourly,alerts"

int weather_build_url_proxy(char *buf, size_t size, const char *base, const weather_settings_t *s)
{
    if (buf == NULL || size == 0 || base == NULL || s == NULL)
        return -1;
    if (strncmp(base, "https://", 8) != 0 && strncmp(base, "http://", 7) != 0)
        return -1;

    size_t n = strlen(base);
    while (n > 0 && base[n - 1] == '/')
        n--;
    for (size_t i = 0; i < n; i++)
    {
        if ((unsigned char)base[i] <= ' ' || base[i] == '?' || base[i] == '#')
            return -1;
    }
    if (n <= 8)
        return -1;

    int w = snprintf(buf, size, "%.*s/onecall?" QUERY_FMT, (int)n, base, s->lat, s->lon, units_name(s->units));
    if (w < 0 || (size_t)w >= size)
    {
        buf[0] = '\0';
        return -1;
    }
    return w;
}

int weather_build_url_owm(char *buf, size_t size, const weather_settings_t *s, const char *apikey)
{
    if (buf == NULL || size == 0 || s == NULL || !weather_apikey_plausible(apikey))
        return -1;

    int w = snprintf(buf, size, "https://api.openweathermap.org/data/3.0/onecall?" QUERY_FMT "&appid=%s",
            s->lat, s->lon, units_name(s->units), apikey);
    if (w < 0 || (size_t)w >= size)
    {
        buf[0] = '\0';
        return -1;
    }
    return w;
}

/* ---------------------------------------------------------------------------------------------------------------
 * Reply
 *
 * The body is walked by a small scanner that only finds the extent of the values of the top-level object; `current`
 * and each element of `daily` are then parsed on their own by cJSON. A whole-body cJSON tree of a week is about 20 KB
 * (one node of about 60 bytes per value, 40 values a day) on top of the body, taken while the HTTP server runs.
 * ------------------------------------------------------------------------------------------------------------- */

#define SCAN_MAX_DEPTH  32

typedef struct {
    const char *p;
    const char *end;
} scan_t;

static void scan_ws(scan_t *s)
{
    while (s->p < s->end && (*s->p == ' ' || *s->p == '\t' || *s->p == '\n' || *s->p == '\r'))
        s->p++;
}

/* s->p is on the opening quote; leaves it after the closing one. */
static bool scan_string(scan_t *s)
{
    s->p++;
    while (s->p < s->end)
    {
        char c = *s->p++;
        if (c == '\\')
        {
            if (s->p >= s->end)
                return false;
            s->p++;
        }
        else if (c == '"')
            return true;
    }
    return false;
}

/* Moves over one JSON value (it does not check it: cJSON does, on what is kept). */
static bool scan_value(scan_t *s)
{
    if (s->p >= s->end)
        return false;

    char c = *s->p;
    if (c == '"')
        return scan_string(s);

    if (c == '{' || c == '[')
    {
        int depth = 0;
        while (s->p < s->end)
        {
            c = *s->p;
            if (c == '"')
            {
                if (!scan_string(s))
                    return false;
                continue;
            }
            s->p++;
            if (c == '{' || c == '[')
            {
                if (++depth > SCAN_MAX_DEPTH)
                    return false;
            }
            else if ((c == '}' || c == ']') && --depth == 0)
                return true;
        }
        return false;
    }

    const char *start = s->p;
    while (s->p < s->end && *s->p != ',' && *s->p != '}' && *s->p != ']' &&
            *s->p != ' ' && *s->p != '\t' && *s->p != '\n' && *s->p != '\r')
        s->p++;
    return s->p > start;
}

static bool key_is(const char *key, size_t len, const char *name)
{
    return strlen(name) == len && memcmp(key, name, len) == 0;
}

static bool get_num(const cJSON *obj, const char *key, double *out)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!cJSON_IsNumber(item) || !isfinite(item->valuedouble))
        return false;
    *out = item->valuedouble;
    return true;
}

/* A temperature in the units of the request. Anything the planet cannot give in these units (a reply in kelvin
 * for example: 290) refuses the whole reply, rather than showing 290°. */
static bool to_temp(double v, weather_units_t units, int16_t *out)
{
    double lo = (units == WEATHER_UNITS_IMPERIAL) ? -130.0 : -90.0;
    double hi = (units == WEATHER_UNITS_IMPERIAL) ?  160.0 :  70.0;
    if (v < lo || v > hi)
        return false;
    *out = (int16_t)lround(v);
    return true;
}

static uint8_t to_percent(double v)
{
    if (v < 0)
        v = 0;
    if (v > 100)
        v = 100;
    return (uint8_t)lround(v);
}

/* weather[0].icon ("10d") and weather[0].main ("Rain"). Missing or odd: left empty, never invented. */
static void get_condition(const cJSON *obj, char icon[WEATHER_ICON_LEN], char main[WEATHER_MAIN_LEN])
{
    icon[0] = '\0';
    main[0] = '\0';

    const cJSON *arr = cJSON_GetObjectItemCaseSensitive(obj, "weather");
    const cJSON *first = cJSON_IsArray(arr) ? cJSON_GetArrayItem(arr, 0) : NULL;
    if (!cJSON_IsObject(first))
        return;

    const cJSON *i = cJSON_GetObjectItemCaseSensitive(first, "icon");
    if (cJSON_IsString(i) && i->valuestring != NULL && strlen(i->valuestring) == 3 &&
            isdigit((unsigned char)i->valuestring[0]) && isdigit((unsigned char)i->valuestring[1]) &&
            (i->valuestring[2] == 'd' || i->valuestring[2] == 'n'))
        memcpy(icon, i->valuestring, WEATHER_ICON_LEN);

    /* One word of letters; anything else is dropped (the panel draws it as it is), and a long one is cut. */
    const cJSON *m = cJSON_GetObjectItemCaseSensitive(first, "main");
    if (cJSON_IsString(m) && m->valuestring != NULL)
    {
        size_t o = 0;
        for (const char *c = m->valuestring; *c != '\0' && o < WEATHER_MAIN_LEN - 1; c++)
        {
            if (isalpha((unsigned char)*c))
                main[o++] = *c;
        }
        main[o] = '\0';
    }
}

static bool fill_now(const cJSON *cur, weather_units_t units, weather_data_t *out)
{
    double v, dt;
    if (!cJSON_IsObject(cur) || !get_num(cur, "temp", &v) || !get_num(cur, "dt", &dt))
        return false;
    if (!to_temp(v, units, &out->now.temp) || dt < 1e9 || dt > 4e9)
        return false;
    out->observed = (int64_t)dt;

    get_condition(cur, out->now.icon, out->now.main);
    return true;
}

static bool fill_day(const cJSON *day, weather_units_t units, int32_t tz_offset, weather_day_t *out)
{
    double v, dt;
    if (!cJSON_IsObject(day) || !get_num(day, "dt", &dt) || dt < 1e9 || dt > 4e9)
        return false;
    out->local_time = (int64_t)dt + tz_offset;

    const cJSON *temp = cJSON_GetObjectItemCaseSensitive(day, "temp");
    if (!cJSON_IsObject(temp))
        return false;
    if (!get_num(temp, "min", &v) || !to_temp(v, units, &out->temp_min))
        return false;
    if (!get_num(temp, "max", &v) || !to_temp(v, units, &out->temp_max))
        return false;
    out->temp_day = (int16_t)((out->temp_min + out->temp_max) / 2);
    if (get_num(temp, "day", &v) && !to_temp(v, units, &out->temp_day))
        return false;

    out->pop = get_num(day, "pop", &v) ? to_percent(v * 100.0) : 0;
    get_condition(day, out->icon, out->main);
    return true;
}

/* v..v+len is the value of "daily". */
static bool parse_daily(const char *v, size_t len, weather_units_t units, int32_t tz_offset, weather_data_t *out)
{
    scan_t s = { v, v + len };
    if (s.p >= s.end || *s.p != '[')
        return false;
    s.p++;

    out->day_count = 0;
    for (;;)
    {
        scan_ws(&s);
        if (s.p >= s.end)
            return false;
        if (*s.p == ']')
            return true;
        if (*s.p == ',')
        {
            s.p++;
            continue;
        }

        const char *start = s.p;
        if (!scan_value(&s))
            return false;
        if (out->day_count >= WEATHER_DAYS_MAX)
            continue;               /* One Call gives 8; more are not needed */

        cJSON *item = cJSON_ParseWithLength(start, (size_t)(s.p - start));
        bool ok = item != NULL && fill_day(item, units, tz_offset, &out->day[out->day_count]);
        cJSON_Delete(item);
        if (!ok)
            return false;
        out->day_count++;
    }
}

weather_status_t weather_parse_onecall(const char *body, size_t len, weather_units_t units, weather_data_t *out)
{
    if (body == NULL || out == NULL)
        return WEATHER_ERR_REPLY;

    weather_data_t *tmp = calloc(1, sizeof(*tmp));
    if (tmp == NULL)
        return WEATHER_ERR_MEMORY;

    tmp->units = units;
    scan_t s = { body, body + len };
    bool have_now = false, have_daily = false, ok = false;
    cJSON *cur = NULL;
    int32_t tz_offset = 0;
    const char *cur_v = NULL, *daily_v = NULL;
    size_t cur_len = 0, daily_len = 0;

    scan_ws(&s);
    if (s.p >= s.end || *s.p != '{')
        goto done;
    s.p++;

    /* First pass over the top-level keys: where `current` and `daily` are, and the offset of the time zone, which
     * the days need and which may come after them. */
    for (;;)
    {
        scan_ws(&s);
        if (s.p >= s.end)
            goto done;
        if (*s.p == '}')
            break;
        if (*s.p == ',')
        {
            s.p++;
            continue;
        }
        if (*s.p != '"')
            goto done;

        const char *key = s.p + 1;
        if (!scan_string(&s))
            goto done;
        size_t key_len = (size_t)(s.p - 1 - key);

        scan_ws(&s);
        if (s.p >= s.end || *s.p != ':')
            goto done;
        s.p++;
        scan_ws(&s);

        const char *val = s.p;
        if (!scan_value(&s))
            goto done;
        size_t val_len = (size_t)(s.p - val);

        if (key_is(key, key_len, "current"))
        {
            cur_v = val;
            cur_len = val_len;
        }
        else if (key_is(key, key_len, "daily"))
        {
            daily_v = val;
            daily_len = val_len;
        }
        else if (key_is(key, key_len, "timezone_offset"))
        {
            char num[16];
            if (val_len == 0 || val_len >= sizeof(num))
                goto done;
            memcpy(num, val, val_len);
            num[val_len] = '\0';
            char *end = NULL;
            long t = strtol(num, &end, 10);
            if (end == num || *end != '\0' || t < -18 * 3600 || t > 18 * 3600)
                goto done;
            tz_offset = (int32_t)t;
        }
    }

    if (cur_v == NULL || daily_v == NULL)
        goto done;

    cur = cJSON_ParseWithLength(cur_v, cur_len);
    have_now = fill_now(cur, units, tmp);
    cJSON_Delete(cur);
    if (!have_now)
        goto done;

    tmp->tz_offset = tz_offset;
    have_daily = parse_daily(daily_v, daily_len, units, tz_offset, tmp);
    if (!have_daily || tmp->day_count < 2)
        goto done;

    tmp->valid = true;
    ok = true;

done:
    if (ok)
        *out = *tmp;
    free(tmp);
    return ok ? WEATHER_OK : WEATHER_ERR_REPLY;
}

/* ---------------------------------------------------------------------------------------------------------------
 * Age
 * ------------------------------------------------------------------------------------------------------------- */

int64_t weather_data_age_s(const weather_data_t *d, time_t now)
{
    if (d == NULL || !d->valid || now < 1000000)
        return -1;
    int64_t age = (int64_t)now - d->observed;
    if (age < -600)
        return -1;                      /* observed in the future: the clock is wrong */
    return age < 0 ? 0 : age;
}

static void observed(const weather_data_t *d, time_format_t fmt, bool compact, char out[WEATHER_TIME_BUF])
{
    out[0] = '\0';
    if (d == NULL || !d->valid)
        return;
    time_t t = (time_t)(d->observed + d->tz_offset);
    struct tm tm;
    if (gmtime_r(&t, &tm) == NULL)
        return;
    if (compact)
        time_format_hm_compact(out, WEATHER_TIME_BUF, tm.tm_hour, tm.tm_min, fmt);
    else
        time_format_hm(out, WEATHER_TIME_BUF, tm.tm_hour, tm.tm_min, fmt);
}

void weather_data_observed_hhmm(const weather_data_t *d, time_format_t fmt, char out[WEATHER_TIME_BUF])
{
    observed(d, fmt, false, out);
}

void weather_data_observed_hhmm_compact(const weather_data_t *d, time_format_t fmt, char out[WEATHER_TIME_BUF])
{
    observed(d, fmt, true, out);
}
