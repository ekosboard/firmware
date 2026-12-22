/* A minimal LVGL for the test of simple_date.c (test_widget_drawn.c): objects are real allocations and a label keeps
 * its text, so that a call on a NULL object crashes like it does on the board, and what a widget shows can be read.
 * Not the recording stub of stub_lvgl.c (that one is for the calendar drawing). */
#include "lvgl_stub.h"
#include "core/lv_obj.h"
#include <stdlib.h>
#include <string.h>

#define MAX_OBJ 256
static char texts[MAX_OBJ][64];     /* the text of a label, by object id */

const lv_font_t roboto_bold_24 = { "roboto_bold_24" }, roboto_bold_28 = { "roboto_bold_28" }, roboto_bold_96 = { "roboto_bold_96" },
    roboto_bold_128 = { "roboto_bold_128" };

static lv_obj_t *make(void)
{
    static int next_id = 1;
    lv_obj_t *o = calloc(1, sizeof(*o));
    o->id = next_id++ % MAX_OBJ;
    return o;
}
lv_obj_t *lv_obj_create(lv_obj_t *parent) { (void)parent; return make(); }
lv_obj_t *lv_label_create(lv_obj_t *parent) { (void)parent; return make(); }
void lv_obj_delete(lv_obj_t *o) { free(o); }
void lv_obj_clean(lv_obj_t *o) { (void)o; }
void lv_label_set_text(lv_obj_t *o, const char *t) { strncpy(texts[o->id], t, sizeof(texts[0]) - 1); }
const char *stub_label_text(const lv_obj_t *o) { return texts[o->id]; }
const char *lv_label_get_text(const lv_obj_t *o) { return texts[o->id]; }
void lv_obj_set_pos(lv_obj_t *o, int x, int y) { (void)x; (void)y; o->id += 0; }
void lv_obj_set_size(lv_obj_t *o, int w, int h) { (void)w; (void)h; o->id += 0; }
void widget_frame_apply(lv_obj_t *o, int w, int h) { (void)w; (void)h; if (o != NULL) o->id += 0; }     /* the frame: not what this test is about */
void lv_obj_set_style_text_font(lv_obj_t *o, const lv_font_t *f, lv_style_selector_t s) { (void)f; (void)s; o->id += 0; }
lv_color_t lv_color_hex(uint32_t c) { return c; }
lv_color_t lv_color_black(void) { return 0; }
void lv_obj_remove_flag(lv_obj_t *o, uint32_t f) { (void)f; o->id += 0; }
void lv_obj_set_style_text_color(lv_obj_t *o, lv_color_t c, lv_style_selector_t s) { (void)c; (void)s; o->id += 0; }
void lv_obj_set_style_bg_color(lv_obj_t *o, lv_color_t c, lv_style_selector_t s) { (void)c; (void)s; o->id += 0; }
#define STYLE(name) void lv_obj_set_style_##name(lv_obj_t *o, int32_t v, lv_style_selector_t s) { (void)v; (void)s; o->id += 0; }
STYLE(pad_all) STYLE(pad_right) STYLE(pad_bottom) STYLE(pad_left) STYLE(pad_top) STYLE(bg_opa) STYLE(border_width) STYLE(radius) STYLE(layout)
STYLE(flex_flow) STYLE(border_color) STYLE(border_side) STYLE(border_opa)
