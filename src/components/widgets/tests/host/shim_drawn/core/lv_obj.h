#ifndef SHIM_DRAWN_LV_OBJ_H
#define SHIM_DRAWN_LV_OBJ_H
#include "lvgl_stub.h"
/* what simple_date.c calls and lvgl_stub.h does not declare */
void lv_obj_set_style_flex_main_place(lv_obj_t *obj, int32_t v, lv_style_selector_t sel);
void lv_obj_set_style_flex_cross_place(lv_obj_t *obj, int32_t v, lv_style_selector_t sel);
void lv_obj_set_style_flex_track_place(lv_obj_t *obj, int32_t v, lv_style_selector_t sel);
#endif
