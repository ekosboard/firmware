#include "lvgl_stub.h"
#include <stdio.h>
#include <string.h>

static char trace[1 << 20];
static size_t used;
static lv_obj_t pool[4096];
static int next_id;

const lv_font_t roboto_reg_18 = { "roboto_reg_18" }, roboto_bold_22 = { "roboto_bold_22" }, roboto_bold_24 = { "roboto_bold_24" };

void stub_trace_reset(void) { used = 0; trace[0] = '\0'; next_id = 0; }
const char *stub_trace(void) { return trace; }

static void log_(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#include <stdarg.h>
static void log_(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    used += (size_t)vsnprintf(trace + used, sizeof(trace) - used, fmt, ap);
    va_end(ap);
    if (used < sizeof(trace) - 2)
        trace[used++] = '\n', trace[used] = '\0';
}

static lv_obj_t *make(const char *what, lv_obj_t *parent)
{
    lv_obj_t *o = &pool[next_id];
    o->id = next_id++;
    log_("%s(parent %d) -> %d", what, parent ? parent->id : -1, o->id);
    return o;
}
lv_obj_t *lv_obj_create(lv_obj_t *p) { return make("obj_create", p); }
lv_obj_t *lv_label_create(lv_obj_t *p) { return make("label_create", p); }
void lv_obj_clean(lv_obj_t *o) { log_("clean(%d)", o->id); }
void lv_obj_delete(lv_obj_t *o) { log_("delete(%d)", o->id); }
void lv_label_set_text(lv_obj_t *o, const char *t) { log_("set_text(%d, \"%s\")", o->id, t); }
void lv_obj_set_pos(lv_obj_t *o, int x, int y) { log_("pos(%d, %d, %d)", o->id, x, y); }
void lv_obj_set_size(lv_obj_t *o, int w, int h) { log_("size(%d, %d, %d)", o->id, w, h); }
void lv_obj_set_width(lv_obj_t *o, int w) { log_("width(%d, %d)", o->id, w); }
void lv_obj_set_height(lv_obj_t *o, int h) { log_("height(%d, %d)", o->id, h); }
void lv_obj_set_flex_grow(lv_obj_t *o, int g) { log_("flex_grow(%d, %d)", o->id, g); }
void lv_obj_set_flex_align(lv_obj_t *o, int a, int b, int c) { log_("flex_align(%d, %d, %d, %d)", o->id, a, b, c); }
void lv_label_set_long_mode(lv_obj_t *o, int m) { log_("long_mode(%d, %d)", o->id, m); }
void lv_obj_set_style_text_font(lv_obj_t *o, const lv_font_t *f, lv_style_selector_t s) { log_("style_font(%d, %s, %u)", o->id, f->name, s); }
lv_color_t lv_color_hex(uint32_t c) { return c; }
#define STYLE(name) void lv_obj_set_style_##name(lv_obj_t *o, int32_t v, lv_style_selector_t s) { log_("style_" #name "(%d, %d, %u)", o->id, v, s); }
STYLE(pad_all) STYLE(pad_bottom) STYLE(pad_left) STYLE(pad_right) STYLE(pad_top) STYLE(pad_row) STYLE(margin_all)
STYLE(bg_opa) STYLE(border_width) STYLE(radius) STYLE(layout) STYLE(flex_flow) STYLE(border_color) STYLE(border_side)
STYLE(border_opa)
