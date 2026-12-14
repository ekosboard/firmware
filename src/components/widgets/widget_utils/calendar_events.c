#include "calendar_events.h"
#include "widget.h"
#include "widget_frame.h"
#include "widget_schedule.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdlib.h>
#include <string.h>

/* See calendar_events.h. The log says sizes, counts and durations: never an address, a title, a place or a user name. */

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
    const calendar_events_t *ce = ctx;
    const ical_event_t *ev = &ce->events[index];
    out->dtstart = (time_t)ev->start;
    out->dtend = (time_t)ev->end;
    out->all_day = ev->all_day;
    /* an event that began before today (several days long, or over midnight) goes under today, not under a past day */
    out->day = (time_t)ev->start < ce->today_start ? ce->today_start : (time_t)ev->start;
    out->summary = ev->summary;
}

void calendar_events_render(calendar_events_t *ce, const char *message)
{
    if (message != NULL)
    {
        calendar_view_message(ce->content, message);
        return;
    }
    ce->today_start = local_midnight(time(NULL));
    calendar_view_render(ce->content, ce->count, get_item, ce);
}

/* ---------------------------------------------------------------------------------------------------------------
 * Widget functions
 * ------------------------------------------------------------------------------------------------------------- */

esp_err_t calendar_events_draw(calendar_events_t *ce, ical_event_t *storage, widget_t *widget, lv_obj_t *screen,
        cal_feed_status_t initial)
{
    memset(ce, 0, sizeof(*ce));
    ce->events = storage;
    widget->child = ce;

    /* without anything to fetch there is nothing to wait for: say so at once */
    return calendar_view_create(screen, widget, &ce->content,
            initial == CAL_FEED_NO_CALENDAR ? calendar_feed_status_text(initial) : "Loading...");
}

esp_err_t calendar_events_erase(widget_t *widget)
{
    if (widget->lv_obj != NULL)
        lv_obj_delete(widget->lv_obj);
    widget->lv_obj = NULL;
    widget->child = NULL;
    return ESP_OK;
}

esp_err_t calendar_events_resize(widget_t *widget)
{
    if (widget->lv_obj == NULL)
        return ESP_OK;                  /* never drawn: nothing to move */
    lv_obj_set_size(widget->lv_obj, widget->width, widget->height);
    lv_obj_set_pos(widget->lv_obj, widget->pos_x, widget->pos_y);
    widget_frame_apply(widget->lv_obj, widget->width, widget->height);   /* the size may have crossed the limit */
    return ESP_OK;
}

/* ---------------------------------------------------------------------------------------------------------------
 * The update
 * ------------------------------------------------------------------------------------------------------------- */

static void ical_log(void *user, const char *msg)
{
    ESP_LOGI((const char *)user, "%s", msg);
}

static void log_memory(const char *tag, const char *when)
{
    ESP_LOGI(tag, "%s: free internal %u (lowest ever %u, largest block %u), free external %u, task stack never below %u bytes free",
            when, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
            (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
            (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)uxTaskGetStackHighWaterMark(NULL));
}

/* The events found by one reading: out of the internal RAM, which an update needs for its TLS session and which stays
 * short (an allocation under 16 KB goes there by default). */
static ical_event_t *alloc_events(size_t n)
{
    ical_event_t *p = heap_caps_malloc(n * sizeof(*p), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p != NULL ? p : malloc(n * sizeof(*p));
}

static cal_feed_status_t status_from_fetch(esp_err_t err, int http)
{
    if (err == ESP_ERR_INVALID_SIZE)
        return CAL_FEED_TOO_BIG;
    if (err == ESP_ERR_NO_MEM)
        return CAL_FEED_MEMORY;
    if (err != ESP_OK)
        return CAL_FEED_UNAVAILABLE;
    return calendar_feed_status_from_http(http);
}

esp_err_t calendar_events_update(calendar_events_t *ce, const calendar_source_t *src)
{
    const char *tag = src->tag;
    int days, max_events;
    if (!calendar_feed_settings(src->days, src->max_events, &days, &max_events))
        ESP_LOGW(tag, "days_ahead or max_events is not a usable number: using %d days, at most %d events", days, max_events);

    cal_feed_status_t status = src->status;
    if (status == CAL_FEED_NO_CALENDAR)
    {
        /* nothing to fetch, and what was shown before belongs to an address that is gone */
        ce->count = 0;
        ce->have_data = false;
        calendar_events_render(ce, calendar_feed_status_text(status));
        return ESP_OK;
    }
    if (status == CAL_FEED_BAD_URL)
        ESP_LOGW(tag, "the calendar address is not an http(s) or webcal address");

    if (status == CAL_FEED_OK && !widget_schedule_time_is_synced())
        status = CAL_FEED_NO_TIME;

    ical_event_t *found = NULL;
    size_t count = 0;
    int64_t now = 0;
    int64_t t_start = esp_timer_get_time(), t_got = t_start, t_parsed = t_start;

    if (status == CAL_FEED_OK)
    {
        char *body = NULL;
        int http = -1, len = 0;
        log_memory(tag, "before the request");
        if (src->tls && heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < CAL_TLS_INTERNAL_MIN)
        {
            /* A TLS session takes about 45 KB of internal RAM at its peak (measured). While the HTTP server is up the board
             * has about 45 KB free: the handshake then ends with the heap down to a few hundred bytes, or fails.
             * Not tried: what is on the screen stays, and the update manager runs this update again when the session ends. */
            ESP_LOGW(tag, "not enough internal memory for a TLS session now (%u bytes free, %u needed): update postponed",
                    (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)CAL_TLS_INTERNAL_MIN);
            return ESP_FAIL;
        }
        now = (int64_t)time(NULL);
        const esp_err_t err = src->fetch(src->user, now, days, &body, &http, &len);
        t_got = esp_timer_get_time();

        status = status_from_fetch(err, http);
        if (err != ESP_OK)
            ESP_LOGW(tag, "request failed: %s (http status %d)", esp_err_to_name(err), http);
        else if (status != CAL_FEED_OK)
            ESP_LOGW(tag, "the server answered http status %d", http);

        if (status == CAL_FEED_OK)
        {
            log_memory(tag, "answer received");
            if (src->unwrap != NULL)
            {
                int out_len = len;
                status = src->unwrap(src->user, body, len, &out_len);
                if (status == CAL_FEED_OK)
                    len = out_len;
                else
                    ESP_LOGW(tag, "the answer of %d bytes was not used", len);
            }
        }
        if (status == CAL_FEED_OK && len == 0)
            ESP_LOGI(tag, "no event in the answer");        /* a valid answer: nothing on in the window */
        else if (status == CAL_FEED_OK)
        {
            found = alloc_events((size_t)max_events);
            if (found == NULL)
                status = CAL_FEED_MEMORY;
            else
            {
                ical_stats_t stats;
                status = calendar_feed_read(body, (size_t)len, now, days, getenv("TZ"), ical_log, (void *)tag,
                        found, (size_t)max_events, &count, &stats);
                if (status == CAL_FEED_OK)
                    ESP_LOGI(tag, "%d bytes: %u event(s) read, %u on in the next %d days, %u shown",
                            len, (unsigned)stats.vevents, (unsigned)stats.in_window, days, (unsigned)count);
                else
                    ESP_LOGW(tag, "the %d bytes were not used (state %d)", len, (int)status);
            }
        }
        free(body);                         /* before the drawing: it is the large block */
        t_parsed = esp_timer_get_time();
    }

    if (status == CAL_FEED_OK)
    {
        if (count > 0)
            memcpy(ce->events, found, count * sizeof(*found));
        ce->count = (uint8_t)count;
        ce->have_data = true;
        calendar_events_render(ce, NULL);
    }
    else
    {
        size_t left = ce->count;
        const char *message = calendar_feed_failure_message(ce->events, &left, ce->have_data, (int64_t)time(NULL), status);
        ce->count = (uint8_t)left;
        calendar_events_render(ce, message);
    }
    free(found);

    const int64_t t_drawn = esp_timer_get_time();
    ESP_LOGI(tag, "update %s: download %lld ms, read %lld ms, draw %lld ms",
            status == CAL_FEED_OK ? "done" : "failed", (long long)((t_got - t_start) / 1000),
            (long long)((t_parsed - t_got) / 1000), (long long)((t_drawn - t_parsed) / 1000));
    log_memory(tag, "after the update");
    return status == CAL_FEED_OK ? ESP_OK : ESP_FAIL;
}
