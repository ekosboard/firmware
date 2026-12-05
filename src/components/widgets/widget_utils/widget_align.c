#include "widget_align.h"

uint32_t widget_align_interval_ms(uint32_t interval_ms)
{
    uint32_t minutes_ms = (interval_ms / 60000U) * 60000U;
    return (minutes_ms < WIDGET_ALIGN_MIN_INTERVAL_MS) ? WIDGET_ALIGN_MIN_INTERVAL_MS : minutes_ms;
}

uint32_t widget_align_elapsed_ms(uint32_t now_ms, uint32_t stamp_ms)
{
    int32_t diff = (int32_t)(now_ms - stamp_ms);
    return (diff > 0) ? (uint32_t)diff : 0;
}

int32_t widget_align_utc_offset_s(time_t utc, const struct tm *local)
{
    int32_t local_of_day = local->tm_hour * 3600 + local->tm_min * 60 + local->tm_sec;
    int32_t utc_of_day = (int32_t)(utc % 86400);
    int32_t offset = local_of_day - utc_of_day;

    if (offset > 14 * 3600)
        offset -= 86400;
    else if (offset < -12 * 3600)
        offset += 86400;
    return offset;
}

/* Floor division for a positive divisor (the times are positive once the clock is synced; a negative
 * value only comes from a bad input and must not give a boundary in the future). */
static int64_t floor_div(int64_t a, int64_t b)
{
    int64_t q = a / b;
    if ((a % b != 0) && (a < 0))
        q--;
    return q;
}

int64_t widget_align_display_time_s(int64_t now_utc_ms)
{
    return floor_div(now_utc_ms + WIDGET_ALIGN_DISPLAY_AHEAD_MS, 1000);
}

int64_t widget_align_wait_ms(int64_t now_utc_ms, int32_t utc_offset_s, uint32_t interval_ms)
{
    int64_t interval = widget_align_interval_ms(interval_ms);
    int64_t offset = (int64_t)utc_offset_s * 1000;
    int64_t shown = now_utc_ms + WIDGET_ALIGN_DISPLAY_AHEAD_MS;

    /* The first boundary (a multiple of the interval in local time) after the time the screen will show. */
    int64_t boundary = (floor_div(shown + offset, interval) + 1) * interval - offset;
    int64_t wait = boundary - shown;

    return (wait > 0 && wait <= WIDGET_ALIGN_LEAD_MS - WIDGET_ALIGN_DISPLAY_AHEAD_MS) ? wait : 0;
}

int64_t widget_align_due_in_ms(int64_t last_update_utc_ms, int64_t now_utc_ms,
                               int32_t utc_offset_s, uint32_t interval_ms)
{
    int64_t interval = widget_align_interval_ms(interval_ms);
    int64_t offset = (int64_t)utc_offset_s * 1000;

    /* Boundary (a multiple of the interval in local time) served by the last update. */
    int64_t served = floor_div(last_update_utc_ms + offset + WIDGET_ALIGN_DISPLAY_AHEAD_MS, interval);

    /* Next one is due LEAD before the following boundary. */
    int64_t due_utc_ms = (served + 1) * interval - offset - WIDGET_ALIGN_LEAD_MS;
    int64_t due_in = due_utc_ms - now_utc_ms;

    return (due_in > 0) ? due_in : 0;
}
