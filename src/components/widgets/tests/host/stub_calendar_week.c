/* The week view is not what run-widgets.sh tests (the list and the states of the widgets against a recording stub of LVGL): these
 * two functions only let calendar_events.c link. The week is drawn on the real LVGL by render-calendar-week/ (run-week-render.sh). */
#include "calendar_week.h"

void calendar_week_draw(lv_obj_t *content, int box_w, int box_h, time_t now, int count, cal_week_event_fn get, const void *ctx,
        int in_window, cal_week_draw_stats_t *stats)
{
    (void)content; (void)box_w; (void)box_h; (void)now; (void)count; (void)get; (void)ctx; (void)in_window; (void)stats;
}

void calendar_week_draw_message(lv_obj_t *content, int box_w, const char *text)
{
    (void)content; (void)box_w; (void)text;
}
