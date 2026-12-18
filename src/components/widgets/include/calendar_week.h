#ifndef CALENDAR_WEEK_H
#define CALENDAR_WEEK_H

/* The week view of the calendar widgets drawn with LVGL: it takes the rectangles and labels that calendar_week_layout.c
 * computed and makes the objects, with the fonts of the project. The text is measured with LVGL's own function, so the
 * number of lines the layout counted is the number the label draws. All calls are made with the LVGL lock held. */

#include "calendar_week_layout.h"
#include "misc/lv_types.h"

typedef struct {
    int objects;                    /* LVGL objects created (rectangles, frames, hatched areas, labels) */
    int elements;                   /* elements of the layout */
    int lines;                      /* text lines drawn */
    cal_week_state_t state;
    cal_week_stats_t layout;
} cal_week_draw_stats_t;

#ifdef __cplusplus
extern "C" {
#endif

    /* Replaces what `content` shows by the week of `now`. `content` must be a plain container of the size of the box with
     * no layout and no padding (calendar_view_set_mode(..., week)). `count` events given by `get`, sorted by start;
     * in_window: what the reader found in the week before its cut (see cal_week_input_t). `stats` may be NULL. A week with
     * no event keeps the headers and says "No upcoming events" under the rule. */
    void calendar_week_draw(lv_obj_t *content, int box_w, int box_h, time_t now, int count, cal_week_event_fn get, const void *ctx,
            int in_window, cal_week_draw_stats_t *stats);

    /* Replaces what `content` shows by one line of text (a state), top left, Regular 22, no grid, in a box `box_w` wide. */
    void calendar_week_draw_message(lv_obj_t *content, int box_w, const char *text);

#ifdef __cplusplus
}
#endif

#endif
