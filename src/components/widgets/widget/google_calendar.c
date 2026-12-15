#include "widget.h"
#include "widget/google_calendar.h"
#include "widget_autogen.h"
#include "widget_config_list.h"
#include "calendar_events.h"
#include "HTTPS_request.h"
#include "esp_attr.h"
#include <stdlib.h>
#include <string.h>

/* The events of a calendar published as an iCal (.ics) address: the "secret address in iCal format" of a Google
 * calendar, or any public .ics. The feed is read whole (ical component: recurrences, time zones, moved occurrences) and
 * drawn by calendar_view.c; what is common to the calendar widgets (the update cycle, the states, the drawing) is in
 * calendar_events.c, so that apple_calendar shows the same thing in the same way.
 *
 * The address is a secret (whoever has it reads the whole calendar): it is kept in the setting only, copied for the
 * request, wiped and freed right after, and never logged; the HTTPS layer does not log it either. */

static const char *TAG = "WIDGET_GOOGLE_CALENDAR";

/* Later (OAuth2 and the Calendar API) this widget_type gets more settings and another source behind the same
 * drawing: the state and the drawing do not depend on where the events come from. */

/* In PSRAM (an event is 248 bytes): the internal RAM is what a TLS session needs. */
static EXT_RAM_BSS_ATTR ical_event_t s_events[CAL_FEED_MAX_EVENTS];
static calendar_events_t s_child;

esp_err_t widget_google_calendar_draw(lv_obj_t *screen)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_GOOGLE_CALENDAR, &widget) != ESP_OK)
        return ESP_FAIL;

    return calendar_events_draw(&s_child, s_events, widget, screen,
            calendar_feed_url_status(widget_config_list_get_value(widget->config, GCAL_CFG_ICS_URL)));
}

esp_err_t widget_google_calendar_erase(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_GOOGLE_CALENDAR, &widget) != ESP_OK)
        return ESP_FAIL;
    return calendar_events_erase(widget);
}

esp_err_t widget_google_calendar_update(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_GOOGLE_CALENDAR, &widget) != ESP_OK)
        return ESP_FAIL;
    return calendar_events_resize(widget);
}

static esp_err_t fetch(void *user, int64_t from, int64_t to, char **body, int *http, int *len)
{
    (void)from;
    (void)to;                           /* the whole feed is read: the window is cut by the reader */
    return https_get_limited((const char *)user, CAL_FEED_BODY_MAX, body, http, len);
}

esp_err_t widget_google_calendar_update_data(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_GOOGLE_CALENDAR, &widget) != ESP_OK)
        return ESP_FAIL;

    calendar_events_t *child = (calendar_events_t *)widget->child;
    if (child == NULL || widget->lv_obj == NULL || child != &s_child)
        return ESP_FAIL;

    cal_feed_status_t status = CAL_FEED_OK;
    char *url = calendar_feed_url(widget_config_list_get_value(widget->config, GCAL_CFG_ICS_URL), &status);
    const calendar_source_t src = {
        .tag = TAG,
        .days = widget_config_list_get_value(widget->config, GCAL_CFG_DAYS_AHEAD),
        .max_events = widget_config_list_get_value(widget->config, GCAL_CFG_MAX_EVENTS),
        .status = status,
        .tls = url != NULL && strncmp(url, "https://", 8) == 0,
        .fetch = fetch,
        .user = url,
    };
    const esp_err_t ret = calendar_events_update(child, &src);

    if (url != NULL)
    {
        memset(url, 0, strlen(url));        /* a secret: not left in the heap */
        free(url);
    }
    return ret;
}
