#ifndef WIDGET_ALIGN_H
#define WIDGET_ALIGN_H

/*
 * Wall-clock alignment of the updates of a widget (the clock).
 *
 * A widget whose template declares the internal setting "align_to_clock" = "true" is not updated
 * "one interval after its last update" but on the multiples of its interval counted from local
 * midnight: with 5m, at 10:00, 10:05, 10:10... (exact for an interval that divides 24 h: 1m, 5m, 10m,
 * 15m, 30m, 1h, 2h...; another one, like 7m, counts from 1970-01-01 local and does not restart at
 * midnight). The board wakes WIDGET_ALIGN_LEAD_MS earlier, because a timer wake needs about 7 s
 * (e-paper basemap restore) before the update manager runs, then the partial refresh. An update shows
 * the minute of (now + WIDGET_ALIGN_DISPLAY_AHEAD_MS), which is the time the screen will show once the
 * refresh is over.
 *
 * Every aligned widget of a screen that is due in the same cycle is updated in ONE hold of the LVGL lock, with one
 * reading of the wall clock (update_manager_task.c, widget_schedule_batch_begin()): the e-paper flush of the first
 * one used to hold the lock for 3 to 13 s before the next one ran, so that the time in the corner of indoor_climate
 * (ahead of the clock in the list) was taken seconds before the clock's and showed another minute when the
 * minute changed in between.
 *
 * Pure arithmetic (no ESP-IDF, no LVGL): checked on the host. The glue is widget_schedule.c.
 */

#include <stdint.h>
#include <time.h>

#define WIDGET_ALIGN_SETTING_KEY            "align_to_clock"

/* The board wakes this long before the boundary. Measured on the board (2026-12-04, GT911, 5m clock): the timer
 * wake is followed by 9.4 s before the update function runs (about 2.4 s of wake-up and 7.0 s of e-paper basemap
 * restore), so the update lands about 0.6 s before the boundary. */
#define WIDGET_ALIGN_LEAD_MS                10000

/* An update shows the minute of (now + this): the time between the call of the update function and the
 * end of the e-paper refresh. Measured on the board: the partial refresh ends 1.0 s after the call (07:24:59.5
 * to 07:25:00.5); 2 s leaves 1 s for the wake to land early. Keep it smaller than WIDGET_ALIGN_LEAD_MS. */
#define WIDGET_ALIGN_DISPLAY_AHEAD_MS       2000

/* The display shows minutes: no aligned widget updates more often than this. */
#define WIDGET_ALIGN_MIN_INTERVAL_MS        60000

#ifdef __cplusplus
extern "C" {
#endif

    /** Interval actually used: a whole number of minutes, at least WIDGET_ALIGN_MIN_INTERVAL_MS (an
     *  interval of 0, or "30s", gives one minute). */
    uint32_t    widget_align_interval_ms(uint32_t interval_ms);

    /** Offset of the local time from UTC, in seconds, from a UTC time and its broken-down local time
     *  (no tm_gmtoff: not every libc fills it). Valid for offsets from -12 h to +14 h. */
    int32_t     widget_align_utc_offset_s(time_t utc, const struct tm *local);

    /** Time since an update, from two readings of the millisecond counter modulo 2^32 (esp_timer / 1000 and
     *  update_data_timestamp). A stamp that is slightly AHEAD of `now_ms` (the update manager stamps an
     *  aligned widget at the moment its update function runs, which is after the `current_time` of the cycle
     *  that the caller may still hold) gives 0, not about 2^32 ms. A stamp more than 2^31 ms old is not
     *  distinguishable from one in the future: 0 as well (24 days, no widget interval comes near it). */
    uint32_t    widget_align_elapsed_ms(uint32_t now_ms, uint32_t stamp_ms);

    /** The time an aligned widget draws: the time of the end of the refresh, that is `now` plus
     *  WIDGET_ALIGN_DISPLAY_AHEAD_MS, in whole seconds (UTC, to be turned into local time by the caller). Every
     *  widget that shows the time of the screen (the clock, the time in the corner of indoor_climate) takes it from
     *  here, with the `now` of its batch (see widget_schedule_batch_begin()), so that two of them on one screen
     *  never show two different minutes in the same refresh. */
    int64_t     widget_align_display_time_s(int64_t now_utc_ms);

    /**
     * How long an update that runs now must still wait to show the right minute: 0 unless the minute mark that
     * follows the end of the refresh (now + WIDGET_ALIGN_DISPLAY_AHEAD_MS) is at most
     * WIDGET_ALIGN_LEAD_MS - WIDGET_ALIGN_DISPLAY_AHEAD_MS away, that is when the board woke for that mark
     * (it wakes LEAD before) and is early: the update would show the previous minute and be due again at once,
     * which draws the widget a second time a flush later (3 s on the board, and the wrong minute stays on the panel
     * in between). Waiting until (mark - AHEAD) shows the mark in the first and only refresh. Never more than
     * LEAD - AHEAD (8 s).
     */
    int64_t     widget_align_wait_ms(int64_t now_utc_ms, int32_t utc_offset_s, uint32_t interval_ms);

    /**
     * Milliseconds from now until the next update of an aligned widget is due (0 when it is due).
     *
     * @param last_update_utc_ms UTC time of the last update, in ms.
     * @param now_utc_ms         UTC time now, in ms.
     * @param utc_offset_s       local offset from UTC, in seconds.
     * @param interval_ms        update interval (widget_align_interval_ms() is applied).
     *
     * The last update showed the minute of (last + WIDGET_ALIGN_DISPLAY_AHEAD_MS), that is it served the
     * last boundary at or before that time. The next one is due WIDGET_ALIGN_LEAD_MS before the boundary
     * that follows.
     */
    int64_t     widget_align_due_in_ms(int64_t last_update_utc_ms, int64_t now_utc_ms,
                                       int32_t utc_offset_s, uint32_t interval_ms);

#ifdef __cplusplus
}
#endif

#endif
