#ifndef SIDE_BAR_H
#define SIDE_BAR_H

#include <stdbool.h>
#include "esp_err.h"
#include "misc/lv_types.h"
#include "side_bar_model.h"

#define SIDE_BAR_FILE_PATH "side_bar.json"

/* The LVGL objects of the bar (design/SPEC.md 4). widget->lv_obj is the bar itself (80 x 480 at x = 720); the three
 * zones STATUS, NAV and LAST are groups of it, so that a change in one zone invalidates the area of that zone only. */
typedef struct side_bar_s {
    lv_obj_t    *rule;                          /* the 2 px rule on the left edge */

    lv_obj_t    *status;                        /* STATUS zone, 80 x 96 at (0, 0) */
    lv_obj_t    *bat_cell;                      /* black cell behind the battery, shown below 15 % */
    lv_obj_t    *bat_icon;                      /* battery glyph */
    lv_obj_t    *bat_pct;                       /* "86%" */
    lv_obj_t    *alert;                         /* gear (config mode) or Wi-Fi alert (last synchronisation failed) */

    lv_obj_t    *last;                          /* LAST zone, 80 x 96 at (0, 384) */
    lv_obj_t    *last_icon;                     /* refresh icon */
    lv_obj_t    *last_time;                     /* "14:32" */
    lv_obj_t    *last_date;                     /* "9 NOV" */

    lv_obj_t    *nav;                           /* NAV zone, 80 x 288 at (0, 96) */
    lv_obj_t    *prev;                          /* arrow up */
    lv_obj_t    *next;                          /* arrow down */
    lv_obj_t    *frame;                         /* 2 px frame of the current box */
    lv_obj_t    *num[SIDE_BAR_MAX_SCREENS];     /* the numbers 1, 2, 3 */
    lv_obj_t    *tap_prev;                      /* touch zones (GT911 variant only; NULL otherwise) */
    lv_obj_t    *tap_next;
    lv_obj_t    *tap_case[SIDE_BAR_MAX_SCREENS];
} side_bar_t;

#ifdef __cplusplus
extern "C" {
#endif

    esp_err_t   widget_side_bar_draw(lv_obj_t *screen);
    esp_err_t   widget_side_bar_erase(void);
    esp_err_t   widget_side_bar_update(void);
    esp_err_t   widget_side_bar_update_data(void);

    /* The bar is drawn on the screen that the display shows (it then has its own gear in config mode). */
    bool        widget_side_bar_on_active_screen(void);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif
