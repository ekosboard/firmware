#include "widget_schedule.h"
#include "widget.h"
#include "widget_align.h"
#include "esp_err.h"
#include "esp_log.h"
#include <sys/time.h>
#include <string.h>
#include <stdio.h>
#include <time.h>

static const char *TAG = "WIDGET_SCHEDULE";

/**
 * @brief Checks whether `now` falls within the [start, end[ window.
 *
 * Handles two cases:
 *   - Normal window  : start <= end  (e.g. 06:00 → 20:00)
 *   - Midnight wrap  : start >  end  (e.g. 22:00 → 06:00)
 */
static bool time_in_window(uint16_t now, uint16_t start, uint16_t end)
{

    if (start <= end)
    {
        // Cas normal : [start, end[
        return (now >= start && now < end);
    }
    else
    {
        // Fenêtre qui traverse minuit : [start, 1440[ ∪ [0, end[
        return (now >= start || now < end);
    }
}

/**
 * @brief Minutes remaining until `target` is reached from `now`.
 *
 * Handles midnight wraparound: if target < now, counts to end of day
 * then to target.
 */
static uint16_t minutes_until(uint16_t now, uint16_t target)
{
    if (target > now)
        return target - now;
    else
        return (WIDGET_SCHEDULE_MINUTES_DAY - now) + target;
}

/* The wall clock of the batch being updated. Read and written under the LVGL lock only (the update manager, the
 * screen drawing and the widget functions all run under it). */
static bool         s_batch_open;
static int64_t      s_batch_now_ms;

static int64_t wall_clock_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

void widget_schedule_batch_begin(void)
{
    s_batch_now_ms = wall_clock_ms();
    s_batch_open = true;
}

void widget_schedule_batch_end(void)
{
    s_batch_open = false;
}

time_t widget_schedule_display_time(void)
{
    return (time_t)widget_align_display_time_s(s_batch_open ? s_batch_now_ms : wall_clock_ms());
}

uint32_t widget_schedule_aligned_wait_ms(const widget_t *widget)
{
    if (widget == NULL || !widget_schedule_is_aligned(widget) || !widget_schedule_time_is_synced())
        return 0;

    struct timeval tv;
    gettimeofday(&tv, NULL);
    struct tm local;
    localtime_r(&tv.tv_sec, &local);
    return (uint32_t)widget_align_wait_ms((int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000,
            widget_align_utc_offset_s(tv.tv_sec, &local), widget->update_data_interval_ms);
}

bool widget_schedule_time_is_synced(void)
{
    struct timeval tv;
    // Epoch 0 signifie que le SNTP n'a pas encore synchronisé
    return gettimeofday(&tv, NULL) == 0 && tv.tv_sec >= 1000000;
}

uint16_t widget_schedule_minutes_now(void)
{
    struct timeval tv;
    if (gettimeofday(&tv, NULL) != 0)
    {
        ESP_LOGW(TAG, "gettimeofday failed — returning 0");
        return 0;
    }

    // Epoch 0 signifie que le SNTP n'a pas encore synchronisé
    if (tv.tv_sec < 1000000)
    {
        ESP_LOGW(TAG, "System time not yet synced — returning 0");
        return 0;
    }

    struct tm local_time;
    localtime_r(&tv.tv_sec, &local_time);

    return (uint16_t)(local_time.tm_hour * 60 + local_time.tm_min);
}

bool widget_schedule_is_in_window(const widget_t *widget)
{
    if (widget == NULL)
        return false;

    // Pas de contrainte configurée
    if (widget->update_schedule_end == WIDGET_SCHEDULE_DISABLED)
        return true;

    uint16_t now = widget_schedule_minutes_now();
    return time_in_window(now, widget->update_schedule_start, widget->update_schedule_end);
}

bool widget_schedule_is_aligned(const widget_t *widget)
{
    if (widget == NULL)
        return false;

    const char *value = widget_config_list_get_value(widget->config, WIDGET_ALIGN_SETTING_KEY);
    return value != NULL && strcmp(value, "true") == 0;
}

/* Interval of a widget: an aligned one counts whole minutes, at least one (its display shows minutes,
 * and an interval of 0 would wake the board in a loop). */
static uint32_t widget_interval_ms(const widget_t *widget)
{
    return widget_schedule_is_aligned(widget) ? widget_align_interval_ms(widget->update_data_interval_ms)
                                              : widget->update_data_interval_ms;
}

/* Delay until the next update of an aligned widget, from the wall clock (see widget_align.h).
 * Returns false when it cannot be computed (never updated, or the time is not synced): the caller then
 * uses the plain interval. */
static bool aligned_ms_until_next_update(const widget_t *widget, uint64_t current_time_ms, uint64_t *delay_ms)
{
    if (widget->update_data_timestamp == 0 || !widget_schedule_time_is_synced())
        return false;

    struct timeval tv;
    if (gettimeofday(&tv, NULL) != 0)
        return false;

    struct tm local;
    localtime_r(&tv.tv_sec, &local);

    int64_t now_utc_ms = (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
    /* Time since the last update, modulo 2^32 ms like update_data_timestamp. The stamp of an aligned widget is
     * the moment its update function ran, which can be after the `current_time_ms` the caller took at the
     * start of its cycle: that is "just now", not 49 days ago (fw#79). */
    uint32_t elapsed_ms = widget_align_elapsed_ms((uint32_t)current_time_ms, widget->update_data_timestamp);
    int64_t last_update_utc_ms = now_utc_ms - elapsed_ms;

    *delay_ms = (uint64_t)widget_align_due_in_ms(last_update_utc_ms, now_utc_ms,
            widget_align_utc_offset_s(tv.tv_sec, &local), widget->update_data_interval_ms);
    return true;
}

bool widget_schedule_interval_expired(const widget_t *widget, uint64_t current_time_ms)
{
    if (widget == NULL)
        return false;
    if (widget->update_data_timestamp == 0)
        return true;

    uint64_t delay_ms;
    if (widget_schedule_is_aligned(widget) && aligned_ms_until_next_update(widget, current_time_ms, &delay_ms))
        return delay_ms == 0;

    return (current_time_ms - widget->update_data_timestamp) >= widget_interval_ms(widget);
}

uint64_t widget_schedule_ms_until_next_update(const widget_t *widget, uint64_t current_time_ms)
{
    if (widget == NULL)
        return UINT64_MAX;

    // Calcul du délai purement basé sur l'interval (comportement actuel)
    uint64_t ms_until_interval;
    if (widget->update_data_timestamp == 0)
    {
        ms_until_interval = 0;
    }
    else if (!(widget_schedule_is_aligned(widget) &&
                aligned_ms_until_next_update(widget, current_time_ms, &ms_until_interval)))
    {
        // (a widget on the wall clock whose time is synced took the branch above)
        uint32_t interval_ms = widget_interval_ms(widget);
        uint64_t elapsed = current_time_ms - widget->update_data_timestamp;
        if (elapsed >= interval_ms)
            ms_until_interval = 0;
        else
            ms_until_interval = interval_ms - elapsed;
    }

    // Pas de contrainte horaire → on retourne directement le délai d'interval
    if (widget->update_schedule_end == WIDGET_SCHEDULE_DISABLED)
        return ms_until_interval;

    uint16_t now = widget_schedule_minutes_now();

    // Dans la fenêtre → on respecte l'interval normalement
    if (time_in_window(now, widget->update_schedule_start, widget->update_schedule_end))
        return ms_until_interval;

    // Hors fenêtre → réveil à l'ouverture de la prochaine fenêtre
    uint16_t mins_until_open = minutes_until(now, widget->update_schedule_start);
    uint64_t ms_until_open   = (uint64_t)mins_until_open * 60 * 1000;

    ESP_LOGD(TAG, "Widget hors fenetre — prochaine ouverture dans %u min (%"PRIu64" ms)",
            mins_until_open, ms_until_open);

    return ms_until_open;
}

esp_err_t widget_schedule_parse_time(const char *str, uint16_t *out)
{
    if (!str || !out)
        return ESP_ERR_INVALID_ARG;

    uint16_t hours = 0, minutes = 0;
    if (sscanf(str, "%hu:%hu", &hours, &minutes) != 2)
    {
        ESP_LOGW(TAG, "Failed to parse time string: \"%s\"", str);
        return ESP_ERR_INVALID_ARG;
    }

    if (hours > 23 || minutes > 59)
    {
        ESP_LOGW(TAG, "Time out of range: %02u:%02u", hours, minutes);
        return ESP_ERR_INVALID_ARG;
    }

    *out = hours * 60 + minutes;
    return ESP_OK;
}

void widget_schedule_format_time(uint16_t minutes, char *buf, size_t buf_size)
{
    if (!buf || buf_size < 6)
        return;

    uint16_t h = minutes / 60;
    uint16_t m = minutes % 60;
    snprintf(buf, buf_size, "%02u:%02u", h, m);
}
