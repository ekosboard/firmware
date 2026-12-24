#ifndef CLOCK_H
#define CLOCK_H

#include "esp_err.h"
#include "misc/lv_types.h"

#define CLOCK_FILE_PATH "clock.json"

/* LVGL objects of the clock. Not clock_t: that name belongs to <time.h>. */
typedef struct clock_widget_s {
    lv_obj_t    *time_label;
    lv_obj_t    *weekday_label;
    lv_obj_t    *date_label;
    lv_obj_t    *ampm_label;        /* "AM" / "PM", 12 h only (hidden in 24 h and without a time) */
    lv_obj_t    *rule;              /* the 2 px line between the header and the time (hidden without date) */
} clock_widget_t;

#ifdef __cplusplus
extern "C" {
#endif

    esp_err_t widget_clock_draw(lv_obj_t *screen);
    esp_err_t widget_clock_erase(void);
    esp_err_t widget_clock_update(void);
    esp_err_t widget_clock_update_data(void);

#ifdef __cplusplus
}
#endif

#endif
