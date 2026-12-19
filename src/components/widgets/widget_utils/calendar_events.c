#include "calendar_events.h"
#include "calendar_week.h"
#include "widget.h"
#include "widget_config_list.h"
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
    const ical_event_t *ev = &ce->events[ce->for_week ? ce->map[index] : index];
    out->dtstart = (time_t)ev->start;
    out->dtend = (time_t)ev->end;
    out->all_day = ev->all_day;
    /* an event that began before today (several days long, or over midnight) goes under today, not under a past day */
    out->day = (time_t)ev->start < ce->today_start ? ce->today_start : (time_t)ev->start;
    out->summary = ev->summary;
}

/* The view of the widget now: the setting and the size of its box (the list when the box is under 480 x 320). */
static cal_view_t view_now(const calendar_events_t *ce)
{
    const widget_t *w = ce->widget;
    return calendar_week_pick_view(widget_config_list_get_value(w->config, CAL_CFG_VIEW), w->width, w->height);
}

static void get_week_item(const void *ctx, int index, cal_week_event_t *out)
{
    const calendar_events_t *ce = ctx;
    const ical_event_t *ev = &ce->events[index];
    out->start = ev->start;
    out->end = ev->end;
    out->all_day = ev->all_day;
    out->summary = ev->summary;
}

void calendar_events_render(calendar_events_t *ce, const char *message)
{
    ce->message = message;
    ce->drawn_fmt = time_format_current();
    const cal_view_t view = view_now(ce);
    if (view != CAL_VIEW_LIST || ce->frame != CAL_VIEW_LIST)
    {
        /* the week, or the list again after the week: the box and its container are dressed for it (the list is restored as it was made) */
        calendar_view_set_frame(ce->widget, ce->content, view);
        ce->frame = view;
    }

    if (view != CAL_VIEW_LIST)
    {
        if (message != NULL)
        {
            calendar_week_draw_message(ce->content, ce->widget->width, message);
            return;
        }
        /* static, not on the stack: this runs on the 4 KB stack of widget_manager_task (a PUT), which had 876 bytes left on the board.
         * Always under the LVGL lock, so one at a time. */
        static cal_week_draw_stats_t st;
        /* Events read for the list are the list's window, not the week's: nothing was cut at a cap that the week knows about. */
        const int in_window = ce->for_week ? ce->in_window : ce->count;
        calendar_week_draw(ce->content, ce->widget->width, ce->widget->height, time(NULL), ce->count, get_week_item, ce,
                in_window, &st);
        ESP_LOGI("CAL_WEEK", "week drawn: %d objects, %d text lines, %d events on the week%s", st.objects, st.lines, ce->count,
                st.layout.capped_col >= 0 ? ", the reader stopped at its cap" : "");
        /* where the events fall, no title: blocks placed/blocks of each day, Monday first, then the bars and what was left out */
        const cal_week_stats_t *l = &st.layout;
        ESP_LOGI("CAL_WEEK", "per day (shown/events): %d/%d %d/%d %d/%d %d/%d %d/%d %d/%d %d/%d; bars %d (+%d with no room), %d outside the week",
                l->placed[0], l->timed[0], l->placed[1], l->timed[1], l->placed[2], l->timed[2], l->placed[3], l->timed[3],
                l->placed[4], l->timed[4], l->placed[5], l->timed[5], l->placed[6], l->timed[6], l->bars_ranked, l->bars_hidden,
                l->skipped);
        return;
    }

    if (message != NULL)
    {
        calendar_view_message(ce->content, message);
        return;
    }
    const time_t now = time(NULL);
    int shown = ce->count;
    if (ce->for_week)
    {
        /* The list after the week, before the next update: what the week read from Monday, without what is already over (the reader of
         * the list keeps an event that ends after now). The events in memory are NOT changed: the week needs the finished ones. */
        shown = 0;
        for (uint8_t i = 0; i < ce->count; i++)
            if (ce->events[i].end > now)
                ce->map[shown++] = i;
    }
    ce->today_start = local_midnight(now);
    calendar_view_render(ce->content, shown, get_item, ce);
}

/* ---------------------------------------------------------------------------------------------------------------
 * Widget functions
 * ------------------------------------------------------------------------------------------------------------- */

esp_err_t calendar_events_draw(calendar_events_t *ce, ical_event_t *storage, widget_t *widget, lv_obj_t *screen,
        cal_feed_status_t initial)
{
    memset(ce, 0, sizeof(*ce));
    ce->events = storage;
    ce->widget = widget;
    widget->child = ce;

    /* without anything to fetch there is nothing to wait for: say so at once */
    const char *text = initial == CAL_FEED_NO_CALENDAR ? calendar_feed_status_text(initial) : "Loading...";
    const esp_err_t ret = calendar_view_create(screen, widget, &ce->content, text);
    if (ret == ESP_OK && view_now(ce) != CAL_VIEW_LIST)
        calendar_events_render(ce, text);                  /* the week view says it in its own way */
    return ret;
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

    /* The week is laid out for a size, and the view may have changed with the settings: draw again what is in memory (no network).
     * The list lays itself out and is left alone, as it always was. */
    calendar_events_t *ce = widget->child;
    /* Also when the user changed the time format since the last render: the hours of the list and of the week are written in it, and
     * the events in memory are all that is needed to write them again (no network). */
    if (ce != NULL && ce->widget == widget && ce->content != NULL &&
            (view_now(ce) != CAL_VIEW_LIST || ce->frame != CAL_VIEW_LIST || ce->drawn_fmt != time_format_current()))
    {
        calendar_events_render(ce, ce->message);
        /* What is in memory was read for the other view (the week reads from Monday, the list from now): ask for a new reading,
         * the data refresh that follows a PUT does it for a widget whose stamp is 0. */
        if (ce->have_data && ce->for_week != (view_now(ce) != CAL_VIEW_LIST))
            widget->update_data_timestamp = 0;
    }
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

    /* The week view reads the whole week, Monday to Sunday, the days that are over included, and as many events as the cap gives
     * (days_ahead and max_events are the list's); the list reads [now, now + days_ahead) as it always did. */
    const bool week = view_now(ce) != CAL_VIEW_LIST;

    cal_feed_status_t status = src->status;
    if (status == CAL_FEED_NO_CALENDAR)
    {
        /* nothing to fetch, and what was shown before belongs to an address that is gone */
        ce->count = 0;
        ce->in_window = 0;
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
    ical_stats_t stats;
    memset(&stats, 0, sizeof(stats));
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
        int64_t from = now, to = now + (int64_t)days * 86400;
        if (week)
        {
            time_t day[CAL_WEEK_DAYS + 1];
            calendar_week_days((time_t)now, day);            /* the midnights come from mktime(): a week is 167, 168 or 169 h */
            from = (int64_t)day[0];
            to = (int64_t)day[CAL_WEEK_DAYS];
        }
        const esp_err_t err = src->fetch(src->user, from, to, &body, &http, &len);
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
            const size_t room = week ? (size_t)CAL_FEED_MAX_EVENTS : (size_t)max_events;
            found = alloc_events(room);
            if (found == NULL)
                status = CAL_FEED_MEMORY;
            else
            {
                status = calendar_feed_read_window(body, (size_t)len, from, to, getenv("TZ"), ical_log, (void *)tag,
                        found, room, &count, &stats);
                if (status == CAL_FEED_OK && week)
                    ESP_LOGI(tag, "%d bytes: %u event(s) read, %u on in the week, %u kept", len, (unsigned)stats.vevents,
                            (unsigned)stats.in_window, (unsigned)count);
                else if (status == CAL_FEED_OK)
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
        ce->in_window = (uint16_t)(stats.in_window > 0xffffu ? 0xffffu : stats.in_window);
        ce->have_data = true;
        ce->for_week = week;
        calendar_events_render(ce, NULL);
    }
    else
    {
        const char *message;
        if (week)
        {
            /* The last grid stays while a week of it is still on: nothing is dropped as finished (the days that are over are on
             * the grid); with nothing of this week left, or nothing ever read, the state is shown. */
            time_t day[CAL_WEEK_DAYS + 1];
            calendar_week_days(time(NULL), day);
            bool any = false;
            for (int i = 0; ce->have_data && i < ce->count && !any; i++)
                any = ce->events[i].start < (int64_t)day[CAL_WEEK_DAYS] &&
                    (ce->events[i].end > ce->events[i].start ? ce->events[i].end > (int64_t)day[0] : ce->events[i].start >= (int64_t)day[0]);
            message = any ? NULL : calendar_feed_status_text(status);
        }
        else
        {
            size_t left = ce->count;
            message = calendar_feed_failure_message(ce->events, &left, ce->have_data, (int64_t)time(NULL), status);
            ce->count = (uint8_t)left;
        }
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
