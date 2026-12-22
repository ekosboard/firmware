#ifndef CLOCK_MODEL_H
#define CLOCK_MODEL_H

/*
 * The clock widget without LVGL and without ESP-IDF: what to show (plain strings), which layout class fits a box, and
 * where everything goes. The drawing (widget/clock.c) only applies these numbers and strings, so the look can change
 * without touching the logic, and this file is checked on the host.
 *
 * The layout: the header first (the date, and "AM" / "PM" in 12 h), a 2 px rule, then the time, like the headers of the
 * other widgets (simple_date, the weather, the indoor climate).
 *
 *      class   box        header                                          rule        time
 *      S       200 x 120  "Wed 30 Sep" Bold 22 at 15,12                   16,44       Bold 64 at 13,43
 *      M       280 x 160  "Wednesday" Bold 24 at 15,12, "30 Sep" right    16,48       Bold 96 at 12,46
 *      L       360 x 240  "Wednesday" Bold 48 at 16,4, the full date      16,100      Bold 128 at 10,94
 *                         Regular 24 at 15,65
 *
 * The rule is (w - 32) x 2. Without a valid time the header is "Time not synced" (Regular), the time "--:--".
 *
 * With the date hidden (setting "show_date" = "false"): no header, no rule; the digits are centred in the box (the frame
 * left out), in height and in width. In 12 h "AM" / "PM" goes under the digits, and without a valid time "Time not
 * synced" does: the two lines are then centred together in height, and each one in width.
 */

#include "time_format.h"
#include <stdbool.h>
#include <time.h>

/* Setting "style" of the template: "paper" (black on white, the default) or "block" (white on black). */
#define CLOCK_STYLE_KEY             "style"

/* Setting "show_date" of the template: "true" (the default) or "false". */
#define CLOCK_SHOW_DATE_KEY         "show_date"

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

#define CLOCK_RULE_MARGIN       16      /* left and right of the rule */
#define CLOCK_RULE_H            2
#define CLOCK_AMPM_GAP          8       /* class M: between the date and the AM/PM that follows it */

/* One text of the layout. `x` is the left edge of the label, or its distance from the right edge of the box when
 * `from_right`, or its offset from the middle of the box when `centred` (the label is centred in width); `y` is its
 * top. The font is roboto_bold_<px> or roboto_reg_<px>. */
typedef struct {
    bool    show;
    bool    bold;
    bool    from_right;
    bool    centred;
    int     px;
    int     x, y;
} clock_text_t;

typedef struct {
    clock_class_t   cls;
    clock_text_t    time;
    clock_text_t    weekday;            /* classes M and L */
    clock_text_t    date;               /* the date of the class (date_s, date_m or date_l), or "Time not synced" */
    clock_text_t    ampm;
    bool            has_rule;
    int             rule_x, rule_y, rule_w, rule_h;
} clock_layout_t;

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

    /** The value of the setting "show_date": only "false" hides the date; NULL (not set) and anything else show it. */
    bool    clock_model_parse_show_date(const char *value);

    /**
     * Where everything goes in a box of width x height.
     *
     * @param frame     pixels the frame of the box takes on the right and at the bottom (WIDGET_FRAME_WIDTH, or 0 for a
     *                  box without one); only the centring of the box without date uses it.
     * @param show_date the setting "show_date".
     * @param valid     the view holds a time (false: the "no data" state).
     * @param ampm_w    width in pixels of the "AM" / "PM" text in the font of the class (clock_model_ampm_px()), 0 when
     *                  there is none (24 h, or no time). Class M moves the date to the left by it.
     * @param out       result, always filled.
     */
    void    clock_model_layout(int width, int height, int frame, bool show_date, bool valid, int ampm_w,
                               clock_layout_t *out);

    /** The size of the Bold font of "AM" / "PM" for this class and setting (what ampm_w is measured with). */
    int     clock_model_ampm_px(clock_class_t cls, bool show_date);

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
