#ifndef WIDGET_SCHEDULE_H
#define WIDGET_SCHEDULE_H

#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

// ─────────────────────────────────────────────────────────────────────────────
//  Sentinel
//  update_schedule_end == WIDGET_SCHEDULE_DISABLED → pas de contrainte horaire
// ─────────────────────────────────────────────────────────────────────────────

#define WIDGET_SCHEDULE_DISABLED    0
#define WIDGET_SCHEDULE_MINUTES_DAY 1440  // 24 * 60

struct widget_s;
typedef struct widget_s widget_t;

#ifdef __cplusplus
extern "C" {
#endif

    /**
     * @brief Tells whether the system clock holds a real date (SNTP did run since the boot).
     *
     * The clock keeps counting through light sleep but starts at epoch 0 after a reset, so a
     * board that never joined its Wi-Fi since it was powered has no valid time.
     * widget_schedule_minutes_now() returns 0 in that case, which is also what it returns at
     * exactly 00:00: use this function, not `minutes_now() == 0`, to tell the two apart.
     */
    bool widget_schedule_time_is_synced(void);

    /**
     * @brief Returns the number of minutes elapsed since midnight (local time).
     *
     * Uses gettimeofday() — reliable after SNTP initialization.
     * Returns 0 if the system time is not yet available.
     */
    uint16_t widget_schedule_minutes_now(void);

    /**
     * @brief Checks whether the widget is allowed to update right now.
     *
     * Returns true if:
     *   - No window is configured (update_schedule_end == WIDGET_SCHEDULE_DISABLED)
     *   - Current time is within [start, end[ (midnight wraparound supported)
     *
     * Does not consider the update interval — only the time window constraint.
     *
     * @param widget Widget to evaluate.
     */
    bool widget_schedule_is_in_window(const widget_t *widget);

    /**
     * @brief Computes the delay in ms before the next allowed update.
     *
     * Combines both the interval constraint and the time window constraint.
     * Returns the greater of the two — ensuring the device does not wake up
     * before the interval expires or outside the scheduled window.
     *
     * Cases covered:
     *   - No window configured → identical to current behavior (interval-based only)
     *   - Inside window, interval expired → 0 (immediate update)
     *   - Inside window, interval not expired → time remaining until interval expires
     *   - Outside window → time until next window opening (midnight wraparound handled)
     *
     * @param widget          Widget to evaluate.
     * @param current_time_ms Current timestamp in ms (esp_timer_get_time() / 1000).
     *
     * @return Delay in ms before the next allowed update.
     */
    uint64_t widget_schedule_ms_until_next_update(const widget_t *widget,
            uint64_t current_time_ms);

    /**
     * @brief Tells whether the widget is updated on the wall clock (see widget_align.h): its template
     * declares the internal setting "align_to_clock" = "true". Only the clock does.
     */
    bool widget_schedule_is_aligned(const widget_t *widget);

    /**
     * @brief Tells whether the update interval of the widget has run out (the window is not looked at).
     *
     * A widget never updated is expired. An aligned widget is expired when its next minute mark is
     * near (see widget_align.h), a normal one when update_data_interval_ms has passed since its last
     * update. An aligned widget whose time is not synced falls back to the interval, at least one minute.
     *
     * @param widget          Widget to evaluate.
     * @param current_time_ms Current timestamp in ms (esp_timer_get_time() / 1000).
     */
    bool widget_schedule_interval_expired(const widget_t *widget, uint64_t current_time_ms);

    /**
     * @brief How long an update of an aligned widget that runs now must wait to show the right minute (see
     * widget_align_wait_ms()); 0 for another widget, when the time is not synced, or when nothing is to wait for.
     */
    uint32_t widget_schedule_aligned_wait_ms(const widget_t *widget);

    /**
     * @brief Opens a batch: the aligned widgets updated until widget_schedule_batch_end() read ONE wall-clock time.
     *
     * Call it under the LVGL lock, before the update functions of the widgets that are updated together, so that
     * the time they draw (widget_schedule_display_time()) is the same to the second (see widget_align.h).
     */
    void widget_schedule_batch_begin(void);

    /** @brief Closes the batch opened by widget_schedule_batch_begin() (under the LVGL lock). */
    void widget_schedule_batch_end(void);

    /**
     * @brief The time a widget draws as "the time of the screen": the end of the refresh, UTC seconds
     * (WIDGET_ALIGN_DISPLAY_AHEAD_MS after the wall clock of the batch, or after the wall clock now when no batch is
     * open: the first draw of a screen). The clock and the time in the corner of indoor_climate use it.
     */
    time_t widget_schedule_display_time(void);

    /**
     * @brief Parses a "HH:MM" string into minutes since midnight.
     *
     * @param str  String in "HH:MM" format (e.g. "06:00", "20:30").
     * @param out  Output value in minutes since midnight [0, 1439].
     *
     * @return ESP_OK on success, ESP_ERR_INVALID_ARG on failure.
     */
    esp_err_t widget_schedule_parse_time(const char *str, uint16_t *out);

    /**
     * @brief Formats minutes since midnight into a "HH:MM" string.
     *
     * @param minutes   Minutes since midnight.
     * @param buf       Destination buffer.
     * @param buf_size  Buffer size (minimum 6: "HH:MM\0").
     */
    void widget_schedule_format_time(uint16_t minutes, char *buf, size_t buf_size);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* WIDGET_SCHEDULE_H */
