#include "widget.h"
#include "widget/google_calendar.h"
#include "widget_autogen.h"
#include "widget_config_list.h"
#include "widget_schedule.h"
#include "calendar_view.h"
#include "calendar_feed.h"
#include "HTTPS_request.h"
#include "ical.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* The events of a calendar published as an iCal (.ics) address: the "secret address in iCal format" of a Google
 * calendar, or any public .ics. The feed is read whole (ical component: recurrences, time zones, moved occurrences),
 * the drawing is the one of apple_calendar (calendar_view.c).
 *
 * The address is a secret (whoever has it reads the whole calendar): it is kept in the setting only, copied for the
 * request, wiped and freed right after, and never logged; the HTTPS layer does not log it either. The log says sizes,
 * counts and durations, never a title, a place or a part of the address. */

static const char *TAG = "WIDGET_GOOGLE_CALENDAR";

/* Internal RAM that must be free before the TLS session (see update_data). Measured on a GT911 board, 2026-12-06: the
 * handshake with Google takes about 45 KB at its peak; free before it: 73 KB in a normal update cycle, 45 KB while the HTTP
 * server runs. */
#define CAL_TLS_INTERNAL_MIN 56000

/* Later (OAuth2 and the Calendar API) this widget_type gets more settings and another source behind the same
 * drawing: the state and the drawing below do not depend on where the events come from. */

static google_calendar_t s_child;

/* ---------------------------------------------------------------------------------------------------------------
 * Drawing
 * ------------------------------------------------------------------------------------------------------------- */

static time_t local_midnight(time_t t)
{
    struct tm tm;
    localtime_r(&t, &tm);
    tm.tm_hour = 0;
    tm.tm_min = 0;
    tm.tm_sec = 0;
    tm.tm_isdst = -1;
    return mktime(&tm);
}

static void get_item(const void *ctx, int index, calendar_view_item_t *out)
{
    const google_calendar_t *child = ctx;
    const ical_event_t *ev = &child->events[index];
    out->dtstart = (time_t)ev->start;
    out->dtend = (time_t)ev->end;
    out->all_day = ev->all_day;
    /* an event that began before today (several days long, or over midnight) goes under today, not under a past day */
    out->day = (time_t)ev->start < child->today_start ? child->today_start : (time_t)ev->start;
    out->summary = ev->summary;
}

static void render(google_calendar_t *child, const char *message)
{
    if (message != NULL)
    {
        calendar_view_message(child->container_content, message);
        return;
    }
    child->today_start = local_midnight(time(NULL));
    calendar_view_render(child->container_content, child->event_count, get_item, child);
}

/* ---------------------------------------------------------------------------------------------------------------
 * Widget functions
 * ------------------------------------------------------------------------------------------------------------- */

esp_err_t widget_google_calendar_draw(lv_obj_t *screen)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_GOOGLE_CALENDAR, &widget) != ESP_OK)
        return ESP_FAIL;

    memset(&s_child, 0, sizeof(s_child));
    widget->child = &s_child;

    /* without an address there is nothing to wait for: say so at once */
    const cal_feed_status_t st = calendar_feed_url_status(widget_config_list_get_value(widget->config, GCAL_CFG_ICS_URL));
    return calendar_view_create(screen, widget, &s_child.container_content,
            st == CAL_FEED_NO_CALENDAR ? calendar_feed_status_text(st) : "Loading...");
}

esp_err_t widget_google_calendar_erase(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_GOOGLE_CALENDAR, &widget) != ESP_OK)
        return ESP_FAIL;

    if (widget->lv_obj != NULL)
        lv_obj_delete(widget->lv_obj);
    widget->lv_obj = NULL;
    widget->child = NULL;
    return ESP_OK;
}

esp_err_t widget_google_calendar_update(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_GOOGLE_CALENDAR, &widget) != ESP_OK)
        return ESP_FAIL;

    if (widget->lv_obj == NULL)
        return ESP_OK;                  /* never drawn: nothing to move */
    lv_obj_set_size(widget->lv_obj, widget->width, widget->height);
    lv_obj_set_pos(widget->lv_obj, widget->pos_x, widget->pos_y);
    return ESP_OK;
}

static void ical_log(void *user, const char *msg)
{
    (void)user;
    ESP_LOGI(TAG, "%s", msg);
}

static void log_memory(const char *when)
{
    ESP_LOGI(TAG, "%s: free internal %u (lowest ever %u, largest block %u), free external %u, task stack never below %u bytes free",
            when, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
            (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
            (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)uxTaskGetStackHighWaterMark(NULL));
}

/* Shows the state `status` after a failed update: the events of the last update that are still on stay; with none
 * (never read, or all over) the state is written instead. */
static void show_failure(google_calendar_t *child, cal_feed_status_t status)
{
    if (child->have_data)
    {
        child->event_count = (uint8_t)calendar_feed_drop_finished(child->events, child->event_count, (int64_t)time(NULL));
        if (child->event_count > 0)
        {
            render(child, NULL);
            return;
        }
    }
    render(child, calendar_feed_status_text(status));
}

esp_err_t widget_google_calendar_update_data(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_GOOGLE_CALENDAR, &widget) != ESP_OK)
        return ESP_FAIL;

    google_calendar_t *child = (google_calendar_t *)widget->child;
    if (child == NULL || widget->lv_obj == NULL || child != &s_child)
        return ESP_FAIL;

    int days, max_events;
    if (!calendar_feed_settings(widget_config_list_get_value(widget->config, GCAL_CFG_DAYS_AHEAD),
                widget_config_list_get_value(widget->config, GCAL_CFG_MAX_EVENTS), &days, &max_events))
        ESP_LOGW(TAG, "days_ahead or max_events is not a usable number: using %d days, at most %d events", days, max_events);

    cal_feed_status_t status = CAL_FEED_OK;
    char *url = calendar_feed_url(widget_config_list_get_value(widget->config, GCAL_CFG_ICS_URL), &status);

    if (status == CAL_FEED_NO_CALENDAR)
    {
        /* nothing to fetch, and what was shown before belongs to an address that is gone */
        child->event_count = 0;
        child->have_data = false;
        render(child, calendar_feed_status_text(status));
        return ESP_OK;
    }
    if (status == CAL_FEED_BAD_URL)
        ESP_LOGW(TAG, "the calendar address is not an http(s) or webcal address");

    if (status == CAL_FEED_OK && !widget_schedule_time_is_synced())
        status = CAL_FEED_NO_TIME;

    char *body = NULL;
    ical_event_t *found = NULL;
    size_t count = 0;
    int64_t t_start = esp_timer_get_time(), t_got = t_start, t_parsed = t_start;

    if (status == CAL_FEED_OK)
    {
        int http = -1, len = 0;
        log_memory("before the request");
        if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < CAL_TLS_INTERNAL_MIN)
        {
            /* A TLS session to Google takes about 45 KB of internal RAM at its peak (measured). While the HTTP server is
             * up the board has about 45 KB free: the handshake then ends with the heap down to a few hundred bytes, or fails.
             * Not tried: what is on the screen stays, and the update manager runs this update again when the session ends. */
            ESP_LOGW(TAG, "not enough internal memory for a TLS session now (%u bytes free, %u needed): update postponed",
                    (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)CAL_TLS_INTERNAL_MIN);
            if (url != NULL)
            {
                memset(url, 0, strlen(url));
                free(url);
            }
            return ESP_FAIL;
        }
        esp_err_t err = https_get_limited(url, CAL_FEED_BODY_MAX, &body, &http, &len);
        if (url != NULL)
        {
            memset(url, 0, strlen(url));    /* a secret: not left in the heap */
            free(url);
            url = NULL;
        }
        t_got = esp_timer_get_time();

        if (err == ESP_ERR_INVALID_SIZE)
            status = CAL_FEED_TOO_BIG;
        else if (err == ESP_ERR_NO_MEM)
            status = CAL_FEED_MEMORY;
        else if (err != ESP_OK)
            status = CAL_FEED_UNAVAILABLE;
        else
            status = calendar_feed_status_from_http(http);
        if (err != ESP_OK)
            ESP_LOGW(TAG, "request failed: %s (http status %d)", esp_err_to_name(err), http);
        else if (status != CAL_FEED_OK)
            ESP_LOGW(TAG, "the server answered http status %d", http);

        if (status == CAL_FEED_OK)
        {
            log_memory("feed received");
            found = malloc((size_t)max_events * sizeof(*found));
            if (found == NULL)
                status = CAL_FEED_MEMORY;
            else
            {
                const char *tz = getenv("TZ");
                const int64_t now = (int64_t)time(NULL);
                ical_options_t opt = {
                    .now = now,
                    .window_end = now + (int64_t)days * 86400,
                    .board_tz = tz,
                    .log = ical_log,
                };
                ical_stats_t stats;
                const ical_status_t is = ical_parse(body, (size_t)len, &opt, found, (size_t)max_events, &count, &stats);
                status = calendar_feed_status_from_ical(is);
                if (status == CAL_FEED_OK)
                    ESP_LOGI(TAG, "feed of %d bytes: %u event(s) read, %u on in the next %d days, %u shown",
                            len, (unsigned)stats.vevents, (unsigned)stats.in_window, days, (unsigned)count);
                else
                    ESP_LOGW(TAG, "the feed of %d bytes was not used: %s", len, ical_status_text(is));
            }
        }
        free(body);                         /* before the drawing: it is the large block */
        body = NULL;
        t_parsed = esp_timer_get_time();
    }
    if (url != NULL)
    {
        memset(url, 0, strlen(url));
        free(url);
    }

    if (status == CAL_FEED_OK)
    {
        memcpy(child->events, found, count * sizeof(*found));
        child->event_count = (uint8_t)count;
        child->have_data = true;
        render(child, NULL);
    }
    else
        show_failure(child, status);
    free(found);

    const int64_t t_drawn = esp_timer_get_time();
    ESP_LOGI(TAG, "update %s: download %lld ms, read %lld ms, draw %lld ms",
            status == CAL_FEED_OK ? "done" : "failed", (long long)((t_got - t_start) / 1000),
            (long long)((t_parsed - t_got) / 1000), (long long)((t_drawn - t_parsed) / 1000));
    log_memory("after the update");
    return status == CAL_FEED_OK ? ESP_OK : ESP_FAIL;
}
