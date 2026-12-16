#ifndef STUB_LVGL_H
#define STUB_LVGL_H
/* A recording stub of the LVGL calls the calendar drawing makes: each call appends one line to the trace. */
#include <stdint.h>
#include "font.h"
#include "misc/lv_types.h"

struct lv_obj_s { int id; };

#define LV_PART_MAIN 0u
#define LV_STATE_DEFAULT 0u
#define LV_PCT(x) (1000 + (x))
#define LV_SIZE_CONTENT 2001
#define LV_LAYOUT_NONE 0
#define LV_LAYOUT_FLEX 1
#define LV_FLEX_FLOW_COLUMN 1
#define LV_FLEX_FLOW_ROW 2
#define LV_FLEX_ALIGN_SPACE_BETWEEN 3
#define LV_FLEX_ALIGN_CENTER 2
#define LV_BORDER_SIDE_BOTTOM 2
#define LV_BORDER_SIDE_RIGHT 8
#define LV_OPA_30 76
#define LV_LABEL_LONG_DOT 1
typedef uint32_t lv_color_t;
typedef uint32_t lv_style_selector_t;

lv_obj_t *lv_obj_create(lv_obj_t *parent);
lv_obj_t *lv_label_create(lv_obj_t *parent);
void lv_obj_clean(lv_obj_t *obj);
void lv_obj_delete(lv_obj_t *obj);
void lv_label_set_text(lv_obj_t *obj, const char *text);
void lv_obj_set_pos(lv_obj_t *obj, int x, int y);
void lv_obj_set_size(lv_obj_t *obj, int w, int h);
void lv_obj_set_width(lv_obj_t *obj, int w);
void lv_obj_set_height(lv_obj_t *obj, int h);
void lv_obj_set_flex_grow(lv_obj_t *obj, int g);
void lv_obj_update_layout(const lv_obj_t *obj);
void lv_obj_set_flex_align(lv_obj_t *obj, int a, int b, int c);
void lv_label_set_long_mode(lv_obj_t *obj, int mode);
void lv_obj_set_style_text_font(lv_obj_t *obj, const lv_font_t *f, lv_style_selector_t sel);
lv_color_t lv_color_hex(uint32_t c);
#define STYLE(name) void lv_obj_set_style_##name(lv_obj_t *obj, int32_t v, lv_style_selector_t sel);
STYLE(pad_all) STYLE(pad_bottom) STYLE(pad_left) STYLE(pad_right) STYLE(pad_top) STYLE(pad_row) STYLE(margin_all)
STYLE(bg_opa) STYLE(border_width) STYLE(radius) STYLE(layout) STYLE(flex_flow) STYLE(border_color) STYLE(border_side)
STYLE(border_opa)
#undef STYLE

void stub_trace_reset(void);
const char *stub_trace(void);
#endif
