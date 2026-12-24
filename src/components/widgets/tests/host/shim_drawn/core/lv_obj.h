#ifndef SHIM_DRAWN_LV_OBJ_H
#define SHIM_DRAWN_LV_OBJ_H
#include "lvgl_stub.h"
/* what simple_date.c calls and lvgl_stub.h does not declare */
#define LV_OPA_TRANSP 0
#define LV_OPA_COVER 255
#define LV_OBJ_FLAG_SCROLLABLE 16
lv_color_t lv_color_black(void);
const char *lv_label_get_text(const lv_obj_t *obj);
void lv_obj_remove_flag(lv_obj_t *obj, uint32_t flag);
void lv_obj_set_style_text_color(lv_obj_t *obj, lv_color_t c, lv_style_selector_t sel);
void lv_obj_set_style_bg_color(lv_obj_t *obj, lv_color_t c, lv_style_selector_t sel);
#endif
