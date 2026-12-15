#ifndef CALENDAR_VIEW_H
#define CALENDAR_VIEW_H

/* The drawing of the calendar widgets: a frame, and inside it the events grouped by day (a bold day title, then one row
 * per event with its hours on the left and its title). It is the drawing apple_calendar always had, moved out of that
 * widget so that the other calendar widgets (google_calendar, later Outlook ...) look the same. It knows nothing of where
 * the events come from.
 *
 * All calls are made with the LVGL lock held. */

#include <stdbool.h>
#include <time.h>
#include "esp_err.h"
#include "misc/lv_types.h"
#include "calendar_week_layout.h"

typedef struct widget_s widget_t;

typedef struct {
    time_t      dtstart;        /* the hours shown on the row */
    time_t      dtend;
    bool        all_day;        /* no hours on the row */
    time_t      day;            /* the day title the row goes under: dtstart for an event of today or later */
    const char *summary;        /* NULL or empty: "(untitled)" */
} calendar_view_item_t;

/* Gives item `index` (0 <= index < count) of the list the caller holds; the strings stay valid during the render. */
typedef void (*calendar_view_item_fn)(const void *ctx, int index, calendar_view_item_t *out);

#ifdef __cplusplus
extern "C" {
#endif

    /* The frame of the widget on `screen` (sets widget->lv_obj) and, inside it, the container the events go in
     * (*content), holding one label with `initial_text`. */
    esp_err_t calendar_view_create(lv_obj_t *screen, widget_t *widget, lv_obj_t **content, const char *initial_text);

    /* Replaces what `content` shows by the `count` items, in the order given (the caller sorts them). With no item:
     * "No upcoming events". */
    void calendar_view_render(lv_obj_t *content, int count, calendar_view_item_fn get, const void *ctx);

    /* Dresses the box and its container for a view: CAL_VIEW_LIST as calendar_view_create() made them (padding, flex column,
     * the container takes the room that is left), the week views with no padding and no layout, the container the size of
     * the box, so that the week is drawn at the coordinates of the design. Called again when the widget changes view or
     * size; the list is restored exactly as it was made. */
    void calendar_view_set_frame(widget_t *widget, lv_obj_t *content, cal_view_t view);

    /* Replaces what `content` shows by one line of text (a state: "Loading...", "Calendar unavailable"). */
    void calendar_view_message(lv_obj_t *content, const char *text);

#ifdef __cplusplus
}
#endif

#endif
