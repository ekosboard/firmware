#ifndef WEATHER_DATA_H
#define WEATHER_DATA_H

/* Data side of the weather widgets (`meteo`, `openweathermap`): what is shown, where it comes from, how a reply
 * of One Call 3.0 becomes it. No LVGL and no ESP-IDF call in here (cJSON only), so it can be tested on the host.
 * The drawing is weather_view.h, the glue with the widget framework is weather_widget.h. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "time_format.h"
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WEATHER_DAYS_MAX        8       /* One Call 3.0 gives today and the 7 next days */
#define WEATHER_WEEK_DAYS       7       /* the "week" view shows today and the 6 next days */
#define WEATHER_ICON_LEN        4       /* "10d" and the NUL */
#define WEATHER_MAIN_LEN        16      /* "Thunderstorm" is the longest of the words One Call uses (12) */
#define WEATHER_REPLY_MAX       16384   /* largest reply accepted, in bytes (exclude=minutely,hourly,alerts is about 7 KB) */
#define WEATHER_MAX_AGE_S       (3 * 3600)  /* data older than this are not shown: "No data" instead */

typedef enum {
    WEATHER_UNITS_METRIC,       /* deg C, km/h */
    WEATHER_UNITS_IMPERIAL,     /* deg F, mph */
} weather_units_t;

typedef enum {
    WEATHER_VIEW_TODAY,
    WEATHER_VIEW_TOMORROW,
    WEATHER_VIEW_WEEK,
} weather_view_kind_t;

/* Why an update failed. The panel only says "No data" (the design has no room for more), so each reason has a short
 * text for the log. */
typedef enum {
    WEATHER_OK = 0,
    WEATHER_ERR_LOCATION,       /* latitude or longitude missing, not a number, or out of range */
    WEATHER_ERR_NO_KEY,         /* no API key (openweathermap) */
    WEATHER_ERR_KEY,            /* the key has an impossible form, or the service refused it (401, 403) */
    WEATHER_ERR_NETWORK,        /* the server could not be reached */
    WEATHER_ERR_LIMIT,          /* 429 */
    WEATHER_ERR_SERVER,         /* another HTTP status than 200 */
    WEATHER_ERR_REPLY,          /* too big, cut, not JSON, not what One Call answers, values out of range */
    WEATHER_ERR_MEMORY,
} weather_status_t;

/* "Check the API key", "Weather server unreachable", ... for the log. Never NULL. */
const char *weather_status_text(weather_status_t status);

typedef struct {
    char        icon[WEATHER_ICON_LEN];     /* OpenWeatherMap code ("01d"), empty when the reply had none */
    char        main[WEATHER_MAIN_LEN];     /* the condition in one word: "Clouds", "Rain" (weather[0].main) */
    int16_t     temp;                       /* now, rounded to the nearest degree, in the units of the request */
} weather_now_t;

typedef struct {
    char        icon[WEATHER_ICON_LEN];
    char        main[WEATHER_MAIN_LEN];
    int64_t     local_time;                 /* dt + timezone_offset: gmtime() of it is the date at the place */
    int16_t     temp_day;                   /* the daytime temperature, rounded */
    int16_t     temp_min;
    int16_t     temp_max;
    uint8_t     pop;                        /* probability of precipitation, 0..100 % */
} weather_day_t;

typedef struct {
    bool            valid;                  /* false: nothing below means anything */
    weather_units_t units;                  /* the units the numbers are in */
    double          lat, lon;               /* the place the request was made for */
    int64_t         observed;               /* current.dt, UTC seconds: the age of the data */
    int32_t         tz_offset;              /* seconds east of UTC at the place */
    weather_now_t   now;
    uint8_t         day_count;              /* 2 to WEATHER_DAYS_MAX */
    weather_day_t   day[WEATHER_DAYS_MAX];  /* day[0] is today at the place, day[1] tomorrow */
} weather_data_t;

/* The settings of the user, once read and checked. */
typedef struct {
    double              lat, lon;
    weather_units_t     units;
    weather_view_kind_t view;
} weather_settings_t;

/* ---- settings ------------------------------------------------------------------------------------------------ */

/* Reads a latitude/longitude typed by hand: spaces around are allowed and a comma stands for the point ("50,63").
 * False when it is empty, not entirely a number, not finite, or outside [min, max]. */
bool weather_parse_coord(const char *text, double min, double max, double *out);

/* "metric" or "imperial" (any case) -> true. Anything else -> false and *out is METRIC. */
bool weather_parse_units(const char *text, weather_units_t *out);

/* "today", "tomorrow" or "week" (any case) -> true. Anything else -> false and *out is TODAY. */
bool weather_parse_view(const char *text, weather_view_kind_t *out);

/* An OpenWeatherMap key as far as it can be told without asking the service: 16 to 64 letters and digits. It goes
 * in a URL as it is, so nothing else is let through. */
bool weather_apikey_plausible(const char *key);

/* ---- request ------------------------------------------------------------------------------------------------- */

/* "<base>/onecall?lat=..&lon=..&units=..&exclude=minutely,hourly,alerts" (the proxy of `meteo`; a trailing "/" of
 * base is dropped). Returns the length, or -1 when it does not fit or base is empty. */
int weather_build_url_proxy(char *buf, size_t size, const char *base, const weather_settings_t *s);

/* The same request to OpenWeatherMap itself, with the key. -1 when it does not fit or the key is not plausible. */
int weather_build_url_owm(char *buf, size_t size, const weather_settings_t *s, const char *apikey);

/* ---- reply --------------------------------------------------------------------------------------------------- */

/* Turns the body of a One Call 3.0 reply (`current`, `daily`, `timezone_offset`; the rest is skipped) into *out.
 * The body is not modified and need not end with a NUL. WEATHER_OK, or WEATHER_ERR_REPLY (*out untouched) when the
 * body is not JSON, lacks current.temp or two days with their temp.min / temp.max, or holds a value that cannot be
 * a temperature in these units (a service that ignored `units` and answered in kelvin). Only one `current` and
 * one day at a time are parsed as cJSON trees, so the memory used beside the body is a few KB, not a copy of it. */
weather_status_t weather_parse_onecall(const char *body, size_t len, weather_units_t units, weather_data_t *out);

/* Maps the HTTP status of a reply that was not 2xx. */
weather_status_t weather_status_from_http(int http_status);

/* ---- age ----------------------------------------------------------------------------------------------------- */

/* Age of the data in seconds at `now` (UTC), or -1 when it cannot be told (invalid data, `now` before the
 * observation by more than a few minutes, no valid clock). */
int64_t weather_data_age_s(const weather_data_t *d, time_t now);

/* The time at the place of the observation (the zone of the city, `tz_offset` of the reply, not the one of the board),
 * written as the board writes every time (time_format.h): "14:05" or "2:05 PM". "" when there is no valid data. */
#define WEATHER_TIME_BUF    TIME_FORMAT_BUF
void weather_data_observed_hhmm(const weather_data_t *d, time_format_t fmt, char out[WEATHER_TIME_BUF]);

/* The same in the compact form of time_format.h ("2:05p" in 12 h, the same as above in 24 h), for a header too narrow for the full one. */
void weather_data_observed_hhmm_compact(const weather_data_t *d, time_format_t fmt, char out[WEATHER_TIME_BUF]);

#ifdef __cplusplus
}
#endif

#endif
