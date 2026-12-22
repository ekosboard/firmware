#ifndef SIMPLE_DATE_H
#define SIMPLE_DATE_H

#include "esp_err.h"
#include "misc/lv_types.h"
#include "simple_date_model.h"

#define SIMPLE_DATE_FILE_PATH "simple_date.json"

typedef struct simple_date_s {
    lv_obj_t    *day_of_week_label;
    lv_obj_t    *day_of_month_label;
    lv_obj_t    *rule;                  /* the 2 px line between the two */

    simple_date_layout_t    layout;     /* what the three objects are laid out as now (fonts and positions) */
    bool        laid_out;               /* `layout` is valid: false until the first draw has placed the objects */
} simple_date_t;

#ifdef __cplusplus
extern "C" {
#endif

    esp_err_t   widget_simple_date_draw(lv_obj_t *screen);
    esp_err_t   widget_simple_date_erase(void);
    esp_err_t   widget_simple_date_update(void);
    esp_err_t   widget_simple_date_update_data(void);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif
