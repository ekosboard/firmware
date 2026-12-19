#ifndef CLOCK_MODEL_H
#define CLOCK_MODEL_H

/*
 * Data side of the clock widget: what to show, as plain strings, and which layout class fits a box. No
 * LVGL, no ESP-IDF: the drawing (widget/clock.c) only copies these strings into labels, so the look can
 * change without touching the logic, and this file is checked on the host.
 */

#include "time_format.h"
#include <stdbool.h>
#include <time.h>

/* Setting "style" of the template: "paper" (black on white, the default) or "block" (white on black). */
#define CLOCK_STYLE_KEY             "style"

/* What the date line says while the clock was never set. */
#define CLOCK_NODATA_TIME           "--:--"
#define CLOCK_NODATA_DATE           "Time not synced"

/* Layout classes of the design (SPEC 8.1): reference sizes S 200x120, M 280x160, L 360x240. */
typedef enum {
    CLOCK_CLASS_S,
    CLOCK_CLASS_M,
    CLOCK_CLASS_L,
} clock_class_t;

typedef struct clock_view_s {
    bool    valid;              /* false: no time to show (the clock was never set), "no data" state */
    char    time[TIME_FORMAT_BUF];  /* 24h "14:05", 12h "2:05" (AM/PM apart, in `ampm`), or "--:--" when not valid */
    char    ampm[4];            /* 12h: "AM" or "PM", drawn apart from the digits; "" in 24h and when not valid */
    char    weekday[16];        /* "Wednesday", empty when not valid */
    char    date_s[24];         /* class S: "Wed 3 Dec", or CLOCK_NODATA_DATE */
    char    date_m[24];         /* class M: "3 Dec", or CLOCK_NODATA_DATE */
    char    date_l[24];         /* class L: "3 December 2026", or CLOCK_NODATA_DATE */
} clock_view_t;

#ifdef __cplusplus
extern "C" {
#endif

    /** The largest class whose reference size fits in a box of width x height (S when none does). */
    clock_class_t clock_model_class(int width, int height);

    /**
     * Reads the value of the setting "style".
     *
     * @param value NULL, "paper" or "block" (anything else is refused).
     * @param block true for "block", false for "paper" (and for NULL or a refused value).
     * @return true if the value is NULL (not set), empty or valid; false when it is refused: the caller
     *         logs one line, "paper" is used.
     */
    bool    clock_model_parse_style(const char *value, bool *block);

    /**
     * Builds what the clock shows (no seconds), in 24 h or 12 h (the digits without leading zero, AM/PM apart).
     *
     * @param out    result, always filled.
     * @param synced the system clock holds a real date. false gives the "no data" state, never a time.
     * @param local  the local time to show (the caller adds the time the refresh takes, see widget_align.h).
     * @param fmt    how to write the time (time_format_current() on the board).
     */
    void    clock_model_build(clock_view_t *out, bool synced, const struct tm *local, time_format_t fmt);

#ifdef __cplusplus
}
#endif

#endif
