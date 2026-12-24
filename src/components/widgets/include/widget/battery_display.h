#ifndef BATTERY_DISPLAY_H
#define BATTERY_DISPLAY_H

#include "esp_err.h"
#include "misc/lv_types.h"
#include "battery_display_model.h"

#define BATTERY_DISPLAY_FILE_PATH "battery_display.json"

/* The objects of a drawn widget, and what they show (design SPEC 8.6). `view` is kept so that the layout can be redone alone:
 * a PUT that resizes the box, or that changes `show_voltage`, redraws what the widget holds without asking the provider. */
typedef struct battery_display_s {
    lv_obj_t *icon_label;
    lv_obj_t *pct_label;
    lv_obj_t *voltage_label;        /* hidden without a voltage and in the MINI class */
    lv_obj_t *rule;                 /* the 2 px rule of the M class, hidden elsewhere (a plain object, not a label) */
    battery_display_view_t view;
} battery_display_t;

#ifdef __cplusplus
extern "C" {
#endif

    esp_err_t widget_battery_display_draw(lv_obj_t *screen);
    esp_err_t widget_battery_display_erase(void);
    esp_err_t widget_battery_display_update(void);
    esp_err_t widget_battery_display_update_data(void);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* BATTERY_DISPLAY_H */
