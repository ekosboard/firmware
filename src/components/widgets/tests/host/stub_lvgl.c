#include "lvgl_stub.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include <stdarg.h>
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
void lv_obj_update_layout(const lv_obj_t *o) { (void)o; }
void lv_obj_set_flex_align(lv_obj_t *o, int a, int b, int c) { log_("flex_align(%d, %d, %d, %d)", o->id, a, b, c); }
void lv_label_set_long_mode(lv_obj_t *o, int m) { log_("long_mode(%d, %d)", o->id, m); }
void widget_frame_apply(lv_obj_t *o, int w, int h) { log_("frame(%d, %d, %d)", o->id, w, h); }
void lv_obj_set_style_text_font(lv_obj_t *o, const lv_font_t *f, lv_style_selector_t s) { log_("style_font(%d, %s, %u)", o->id, f->name, s); }
lv_color_t lv_color_hex(uint32_t c) { return c; }
#define STYLE(name) void lv_obj_set_style_##name(lv_obj_t *o, int32_t v, lv_style_selector_t s) { log_("style_" #name "(%d, %d, %u)", o->id, v, s); }
STYLE(pad_all) STYLE(pad_bottom) STYLE(pad_left) STYLE(pad_right) STYLE(pad_top) STYLE(pad_row) STYLE(margin_all)
STYLE(bg_opa) STYLE(border_width) STYLE(radius) STYLE(layout) STYLE(flex_flow) STYLE(border_color) STYLE(border_side)
STYLE(border_opa)

/* the log of the ESP-IDF code under test, and what the stubs of the platform say */
static char log_buf[1 << 18];
static size_t log_used;
void stub_log(const char *tag, const char *fmt, ...)
{
    va_list ap;
    if (log_used + 400 >= sizeof(log_buf))
        return;
    log_used += (size_t)snprintf(log_buf + log_used, 64, "%s: ", tag);
    va_start(ap, fmt);
    log_used += (size_t)vsnprintf(log_buf + log_used, 330, fmt, ap);
    va_end(ap);
    log_buf[log_used++] = '\n';
    log_buf[log_used] = '\0';
}
const char *stub_log_text(void) { return log_buf; }
void stub_log_reset(void) { log_used = 0; log_buf[0] = '\0'; }

size_t stub_free_internal = 80000;
int64_t esp_timer_get_time(void) { static int64_t t; return t += 1000; }
