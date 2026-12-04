#ifndef WEATHER_VIEW_H
#define WEATHER_VIEW_H

/* Drawing of the weather widgets (`meteo`, `openweathermap`): the three views (today, tomorrow, week) in the two
 * classes of the design (S: 200x160, M: 400x240, see SPEC 8.3) and the "No data" state. It only turns a
 * weather_view_model_t into LVGL objects: it does not know where the numbers come from, never touches the network
 * and keeps no state besides its root object. To restyle the widget, weather_view.c (its first block, which holds
 * every font, position and string) is the only file to change.
 * Every call needs the LVGL lock, like any other widget code. */

#include "weather_data.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    lv_obj_t    *root;          /* the box of the widget: it is the lv_obj of the widget */
} weather_view_t;

typedef struct {
    weather_view_kind_t     kind;
    const weather_data_t    *data;      /* NULL: nothing to show ("No data") */
    uint16_t                width;      /* of the widget, in pixels: the class (S or M) depends on it */
    uint16_t                height;
} weather_view_model_t;

/* Creates the box on `screen` at the given place and size (a plain box: no border, no padding, transparent). */
void weather_view_create(weather_view_t *view, lv_obj_t *screen, int x, int y, int w, int h);

/* Draws the model in the box (the box keeps the size it has: set it first), replacing what was drawn. */
void weather_view_render(weather_view_t *view, const weather_view_model_t *model);

#ifdef __cplusplus
}
#endif

#endif
