#ifndef INDOOR_CLIMATE_H
#define INDOOR_CLIMATE_H

#include "esp_err.h"
#include "misc/lv_types.h"

#define INDOOR_CLIMATE_FILE_PATH "indoor_climate.json"

/* LVGL objects of the widget: all created once, shown or hidden according to the class and the state. */
typedef struct indoor_climate_s {
    lv_obj_t    *icon;
    lv_obj_t    *title;
    lv_obj_t    *updated;           /* time of the measurement, or "No data" */
    lv_obj_t    *rule;
    lv_obj_t    *temp;
    lv_obj_t    *temp_unit;
    lv_obj_t    *nodata;            /* class S without data: the line under the rule */
    lv_obj_t    *hum_label;         /* classes M and L */
    lv_obj_t    *press_label;
    lv_obj_t    *hum;               /* class S: "48 %" in one label; M and L: the number, in bold */
    lv_obj_t    *hum_unit;
    lv_obj_t    *press;             /* class S: "1013 hPa" in one label; M and L: the number */
    lv_obj_t    *press_unit;
    lv_obj_t    *air_rule;          /* air band (all classes, none without a gas channel): the rule is class L only */
    lv_obj_t    *air_label;         /* classes M and L */
    lv_obj_t    *air_word;
    lv_obj_t    *air_seg[4];
    lv_obj_t    *air_hatch[4];      /* child of each segment: the hatching of the calibrating state */
} indoor_climate_t;

#ifdef __cplusplus
extern "C" {
#endif

    esp_err_t widget_indoor_climate_draw(lv_obj_t *screen);
    esp_err_t widget_indoor_climate_erase(void);
    esp_err_t widget_indoor_climate_update(void);
    esp_err_t widget_indoor_climate_update_data(void);

#ifdef __cplusplus
}
#endif

#endif
