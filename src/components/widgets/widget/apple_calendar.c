#include "widget.h"
#include "widget/apple_calendar.h"
#include "widget_autogen.h"
#include "widget_config_list.h"
#include "calendar_events.h"
#include "caldav.h"
#include "HTTPS_request.h"
#include "esp_attr.h"
#include "esp_log.h"
#include <stdlib.h>
#include <string.h>

/* The events of a CalDAV calendar (an Apple calendar, Nextcloud, ...): the server is asked for the calendar objects that
 * have an instance on in [now, now + days_ahead), or on the week of the week view (REPORT calendar-query, time-range; the user gives the address of the
 * calendar and an account, an app-specific password for Apple), the iCalendar texts are taken out of the multistatus answer
 * (caldav component) and read by the ical component like a feed: recurrences expanded on the board (the server returns a
 * series ONCE), time zones, moved and cancelled occurrences. What is common to the calendar widgets, the update cycle, the
 * states and the drawing, is in calendar_events.c, so that this widget shows the same thing as google_calendar, in the same
 * way. The password is never logged; the header that carries it lives on the stack of the request only and is wiped. */

static const char *TAG = "WIDGET_APPLE_CALENDAR";

#define IS_EMPTY(s) (!(s) || (s)[0] == '\0')

/* In PSRAM (an event is 248 bytes): the internal RAM is what a TLS session needs. */
static EXT_RAM_BSS_ATTR ical_event_t s_events[CAL_FEED_MAX_EVENTS];
static calendar_events_t s_child;

typedef struct {
    const char *url;
    const char *username;
    const char *password;
} account_t;

esp_err_t widget_apple_calendar_draw(lv_obj_t *screen)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_APPLE_CALENDAR, &widget) != ESP_OK)
        return ESP_FAIL;

    /* without an account there is nothing to wait for: say so at once */
    cal_feed_status_t st = calendar_feed_url_status(widget_config_list_get_value(widget->config, CFG_CALDAV_URL));
    if (st == CAL_FEED_OK && (IS_EMPTY(widget_config_list_get_value(widget->config, CFG_USERNAME)) ||
                IS_EMPTY(widget_config_list_get_value(widget->config, CFG_ASP))))
        st = CAL_FEED_NO_CALENDAR;
    return calendar_events_draw(&s_child, s_events, widget, screen, st);
}

esp_err_t widget_apple_calendar_erase(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_APPLE_CALENDAR, &widget) != ESP_OK)
        return ESP_FAIL;
    return calendar_events_erase(widget);
}

esp_err_t widget_apple_calendar_update(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_APPLE_CALENDAR, &widget) != ESP_OK)
        return ESP_FAIL;
    return calendar_events_resize(widget);
}

static void wipe(char *p, size_t n)
{
    volatile char *v = p;               /* not a memset: the compiler may drop one on a buffer that is not read again */
    while (n-- > 0)
        *v++ = 0;
}

static esp_err_t fetch(void *user, int64_t from, int64_t to, char **body, int *http, int *len)
{
    const account_t *acc = user;
    char report[CALDAV_REPORT_BODY_MAX];
    char auth[CALDAV_AUTH_HEADER_MAX];
    esp_err_t ret = ESP_FAIL;

    const int n = caldav_report_body(report, sizeof(report), from, to);
    if (n > 0 && caldav_basic_auth(acc->username, acc->password, auth, sizeof(auth)))
    {
        const http_header_t headers[] = {
            { "Authorization", auth },
            { "Content-Type",  "application/xml; charset=utf-8" },
            { "Depth",         "1" },
        };
        ret = https_request_limited(acc->url, HTTP_METHOD_REPORT, headers, sizeof(headers) / sizeof(headers[0]),
                report, (size_t)n, CAL_FEED_BODY_MAX, body, http, len);
    }
    else
        ESP_LOGE(TAG, "Failed to build the request (user name with a ':', or an account too long)");
    wipe(auth, sizeof(auth));
    return ret;
}

/* The multistatus answer, down to the iCalendar texts it carries (one calendar object each, a series with its moved
 * occurrences in the same one, as the standard says; if a server splits them, the reader puts them together by UID). */
static cal_feed_status_t unwrap(void *user, char *body, int len, int *out_len)
{
    (void)user;
    size_t n = 0;
    caldav_extract_stats_t st;
    const caldav_status_t s = caldav_extract_calendars(body, (size_t)len, &n, &st);
    if (s != CALDAV_OK)
    {
        ESP_LOGW(TAG, "the answer of the server cannot be read: %s", caldav_status_text(s));
        return s == CALDAV_ERR_NOT_MULTISTATUS ? CAL_FEED_NOT_A_CALENDAR : CAL_FEED_UNAVAILABLE;
    }
    ESP_LOGI(TAG, "%u calendar object(s) in the answer (%u empty)", (unsigned)st.blocks, (unsigned)st.empty);
    *out_len = (int)n;
    return CAL_FEED_OK;
}

esp_err_t widget_apple_calendar_update_data(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_APPLE_CALENDAR, &widget) != ESP_OK)
        return ESP_FAIL;

    calendar_events_t *child = (calendar_events_t *)widget->child;
    if (child == NULL || widget->lv_obj == NULL || child != &s_child)
        return ESP_FAIL;

    const char *username = widget_config_list_get_value(widget->config, CFG_USERNAME);
    const char *password = widget_config_list_get_value(widget->config, CFG_ASP);

    cal_feed_status_t status = CAL_FEED_OK;
    char *url = calendar_feed_url(widget_config_list_get_value(widget->config, CFG_CALDAV_URL), &status);
    if (status == CAL_FEED_OK && (IS_EMPTY(username) || IS_EMPTY(password)))
        status = CAL_FEED_NO_CALENDAR;      /* the account is not filled in */

    const account_t account = { url, username, password };
    const calendar_source_t src = {
        .tag = TAG,
        .days = widget_config_list_get_value(widget->config, CFG_DAYS_AHEAD),
        .max_events = widget_config_list_get_value(widget->config, CFG_MAX_EVENTS),
        .status = status,
        .tls = url != NULL && strncmp(url, "https://", 8) == 0,
        .fetch = fetch,
        .unwrap = unwrap,
        .user = (void *)&account,
    };
    const esp_err_t ret = calendar_events_update(child, &src);

    if (url != NULL)
        free(url);                          /* the address of a calendar is not a secret here: the account is */
    return ret;
}
