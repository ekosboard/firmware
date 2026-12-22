#ifndef SIMPLE_DATE_MODEL_H
#define SIMPLE_DATE_MODEL_H

/*
 * simple_date, what to draw and where (design SPEC 8.5). Pure C: no LVGL, no ESP-IDF call, so that a host test can check every number
 * against the SPEC and against the images of the design.
 *
 * Two layouts, chosen from the size of the box the user gave the widget:
 *
 *      class   reference box   weekday          day of the month   rule
 *      S       170 x 170       Bold 24 at 15,13  Bold 96 at 12,54   16,54  (w - 32) x 2
 *      M       250 x 200       Bold 28 at 15,12  Bold 128 at 10,52  16,56  (w - 32) x 2
 *
 * Everything is anchored to the top left corner of the box; the rule stretches to 16 px from the right edge, and in a box bigger than
 * the reference the rest stays empty (nothing is scaled). Positions are relative to the box, before the frame of widget_frame.h (which
 * sits in the last 4 px on the right and at the bottom and moves nothing).
 *
 * Without a valid time the two texts are "--" (same fonts and positions, but for the weekday of class M, which moves one pixel to the
 * left so that the two dashes start where the letters do) and the rule stays: the box is never empty.
 */

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

typedef enum {
    SIMPLE_DATE_S = 0,      /* 170 x 170, the smallest the template allows */
    SIMPLE_DATE_M,          /* 250 x 200, the default size of the template */
} simple_date_class_t;

/* M needs both dimensions: `if (w >= 250 && h >= 200) M; else S;` */
#define SIMPLE_DATE_M_MIN_W         250
#define SIMPLE_DATE_M_MIN_H         200

#define SIMPLE_DATE_RULE_MARGIN     16      /* left and right of the rule */
#define SIMPLE_DATE_RULE_H          2

/* The widget tests the clock the way it always did: before this epoch (1970-01-02) the time was never set. */
#define SIMPLE_DATE_MIN_EPOCH       100000

/* Sizes of the texts the view writes: "Wednesday" is 9, the longest English name; a locale may need more bytes (UTF-8). */
#define SIMPLE_DATE_WEEKDAY_LEN     32
#define SIMPLE_DATE_DAY_LEN         8

typedef struct {
    simple_date_class_t cls;
    int     weekday_px;                     /* roboto_bold_<weekday_px>: 24 (S) or 28 (M) */
    int     day_px;                         /* roboto_bold_<day_px>: 96 (S) or 128 (M) */
    int     weekday_x, weekday_y;           /* top left corner of the label */
    int     day_x, day_y;
    int     rule_x, rule_y, rule_w, rule_h;
} simple_date_layout_t;

typedef struct {
    bool    has_data;                       /* false: the clock was never set */
    char    weekday[SIMPLE_DATE_WEEKDAY_LEN];   /* "Thursday" (strftime %A) or "--" */
    char    day[SIMPLE_DATE_DAY_LEN];           /* "03" (strftime %d, two digits) or "--" */
} simple_date_view_t;

#ifdef __cplusplus
extern "C" {
#endif

    /* The layout class of a box of w x h pixels. */
    simple_date_class_t simple_date_class(int w, int h);

    /* The numbers of the layout of a box of w x h; `nodata` is the state "--". */
    void simple_date_layout(int w, int h, bool nodata, simple_date_layout_t *out);

    /* What the box says at `now` (seconds since the epoch, local time through localtime_r()). */
    void simple_date_view(time_t now, simple_date_view_t *out);

#ifdef __cplusplus
}
#endif

#endif /* SIMPLE_DATE_MODEL_H */
