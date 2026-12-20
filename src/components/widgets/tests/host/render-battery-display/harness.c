/* Host test and render of the real widget/battery_display.c on the real LVGL 9.2.2 (the managed component of the tree), with the real
 * fonts, battery_display_model.c, side_bar_model.c (the glyph thresholds), widget_frame.c and widget_config_list.c, on the display of the
 * board (800 x 480, I1, direct render, no antialiasing). The provider is a table of scripted readings.
 *
 * What it checks (design SPEC 8.6): for each class (MINI 114x44, S 150x100, M 250x140), each variant (with or without the voltage) and each
 * state (data, no data, low battery, provider error), the objects the widget made: position, size, font, text, colour, hidden or not. Then
 * the transitions of a living widget (reading -> low -> reading, resize across the three classes, the setting turned off and on, erase,
 * update before draw, a missing key, the memory of LVGL): each ends on the very same pixels as a fresh draw of the same state.
 * With an out-dir, every state writes <name>.pbm (the box of the widget, P4, 1 = black, the 4 px frame included); compare.py compares them
 * with the images of the design.
 *
 * Usage: harness [out-dir]. Exit status 0 = every check passed. The readings are those of the design: 86 % 4.03 V, 12 % 3.14 V. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "lvgl.h"
#include "font.h"
#include "widget.h"
#include "widget/battery_display.h"
#include "widget_frame.h"
#include "data_provider.h"
#include "provider_manager.h"
#include "side_bar_model.h"

#define W 800
#define H 480
#define BOX_X 8
#define BOX_Y 8

static int g_checks, g_failed;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_STR(a, b) do { const char *x_ = (a), *y_ = (b); g_checks++; if (strcmp(x_, y_) != 0) { g_failed++; \
    printf("FAIL %s:%d: %s is \"%s\", wanted \"%s\"\n", __FILE__, __LINE__, #a, x_, y_); } } while (0)
#define CHECK_INT(a, b) do { long x_ = (long)(a), y_ = (long)(b); g_checks++; if (x_ != y_) { g_failed++; \
    printf("FAIL %s:%d: %s is %ld, wanted %ld\n", __FILE__, __LINE__, #a, x_, y_); } } while (0)

static const char *g_out;

/* ------------------------------------------------------------------ the platform */

static char g_log[1 << 14];
static size_t g_log_used;
void harness_log(const char *level, const char *tag, const char *fmt, ...)
{
    va_list ap;
    if (g_log_used + 300 >= sizeof(g_log))
        return;
    g_log_used += (size_t)snprintf(g_log + g_log_used, 60, "%s (%s) ", level, tag);
    va_start(ap, fmt);
    g_log_used += (size_t)vsnprintf(g_log + g_log_used, 230, fmt, ap);
    va_end(ap);
    g_log[g_log_used++] = '\n';
    g_log[g_log_used] = '\0';
}
static void log_reset(void) { g_log_used = 0; g_log[0] = '\0'; }
static int log_count(const char *s)
{
    int n = 0;
    for (const char *p = g_log; (p = strstr(p, s)) != NULL; p += strlen(s))
        n++;
    return n;
}

static widget_t g_widget = { .type = WIDGET_TYPE_BATTERY_DISPLAY, .pos_x = BOX_X, .pos_y = BOX_Y, .width = 150, .height = 100 };
esp_err_t get_widget_by_type(const widget_type_t type, widget_t **w)
{
    if (type != WIDGET_TYPE_BATTERY_DISPLAY)
        return ESP_FAIL;
    *w = &g_widget;
    return ESP_OK;
}
bool widget_is_drawn(const widget_t *w) { return w != NULL && w->lv_obj != NULL && w->child != NULL; }

/* The provider: "battery" answers what the scenario says. */
typedef enum { R_DATA, R_NONE, R_ERROR, R_NOPCT } kind_t;
static provider_data_t g_data;
static bool g_present;
static int g_provider_calls;

static void provider_script(kind_t kind, float pct, float volt)
{
    memset(&g_data, 0, sizeof g_data);
    g_present = kind != R_NONE;
    g_data.status = kind == R_ERROR ? PROVIDER_STATUS_ERROR_READ : PROVIDER_STATUS_OK;
    if (kind == R_DATA || kind == R_NOPCT)
    {
        int n = 0;
        if (kind == R_DATA)
        {
            strcpy(g_data.values[n].key, "battery_pct");
            g_data.values[n].type = PROVIDER_VAL_FLOAT;
            g_data.values[n++].val.f = pct;
        }
        strcpy(g_data.values[n].key, "battery_voltage");
        g_data.values[n].type = PROVIDER_VAL_FLOAT;
        g_data.values[n++].val.f = volt;
        g_data.count = (uint8_t)n;
    }
}

esp_err_t provider_get(const char *name, const provider_data_t **out)
{
    g_provider_calls++;
    if (strcmp(name, "battery") != 0 || !g_present)
        return ESP_ERR_NOT_FOUND;
    *out = &g_data;
    return ESP_OK;
}

esp_err_t provider_data_get_float(const provider_data_t *data, const char *key, float *out)
{
    for (int i = 0; i < data->count; i++)
    {
        if (strcmp(data->values[i].key, key) == 0 && data->values[i].type == PROVIDER_VAL_FLOAT)
        {
            *out = data->values[i].val.f;
            return ESP_OK;
        }
    }
    return ESP_ERR_NOT_FOUND;
}

/* ------------------------------------------------------------------ the display */

static uint8_t g_buf[W * H / 8 + 8];
static uint8_t g_fb[W * H / 8];
static lv_obj_t *g_screen;

static uint32_t tick_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000u + t.tv_nsec / 1000000u);
}

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    (void)a;
    memcpy(g_fb, px + 8, sizeof g_fb);
    lv_display_flush_ready(d);
}

static int pixel_black(int x, int y)
{
    return ((g_fb[y * (W / 8) + x / 8] >> (7 - x % 8)) & 1) == 0;
}

static void settle(void)
{
    for (int i = 0; i < 4; i++)
        lv_refr_now(NULL);
}

#define BOX_MAX (480 * 320)       /* the biggest box the tests draw */
typedef struct { int w, h; unsigned char px[BOX_MAX]; } bitmap_t;
static bitmap_t g_bm_a, g_bm_b;     /* two snapshots to compare */

static void snapshot(bitmap_t *b, int w, int h)
{
    b->w = w;
    b->h = h;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            b->px[y * w + x] = (unsigned char)pixel_black(BOX_X + x, BOX_Y + y);
}

static bool same_bitmap(const bitmap_t *a, const bitmap_t *b)
{
    return a->w == b->w && a->h == b->h && memcmp(a->px, b->px, (size_t)a->w * (size_t)a->h) == 0;
}

static int black_count(const bitmap_t *b, int x0, int y0, int x1, int y1)   /* [x0, x1) x [y0, y1) */
{
    int n = 0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            n += b->px[y * b->w + x];
    return n;
}

static void write_pbm(const char *name, const bitmap_t *b)
{
    if (g_out == NULL)
        return;
    char path[400];
    snprintf(path, sizeof path, "%s/%s.pbm", g_out, name);
    FILE *f = fopen(path, "wb");
    if (!f)
    {
        perror(path);
        exit(2);
    }
    fprintf(f, "P4\n%d %d\n", b->w, b->h);
    for (int y = 0; y < b->h; y++)
        for (int bx = 0; bx < (b->w + 7) / 8; bx++)
        {
            int v = 0;
            for (int i = 0; i < 8; i++)
                v = (v << 1) | ((bx * 8 + i < b->w) ? b->px[y * b->w + bx * 8 + i] : 0);
            fputc(v, f);
        }
    fclose(f);
}

/* ------------------------------------------------------------------ driving the widget */

/* The settings of an instance: show_voltage as the scenario says (NULL: the key is not in the list, like an instance of a firmware
 * whose template had no such setting), and the two internal ones of the template. */
static void set_config(const char *show_voltage)
{
    widget_config_list_free(g_widget.config);
    g_widget.config = NULL;
    g_widget.config = widget_config_list_create_node(g_widget.config, "data_key", "battery_pct");
    g_widget.config = widget_config_list_create_node(g_widget.config, "data_source", "battery");
    if (show_voltage != NULL)
        g_widget.config = widget_config_list_create_node(g_widget.config, "show_voltage", show_voltage);
}

static void set_config_value(const char *key, const char *value)
{
    widget_config_t *n = widget_config_list_find(g_widget.config, key);
    if (n == NULL)
    {
        g_widget.config = widget_config_list_create_node(g_widget.config, key, value);
        return;
    }
    free(n->value);
    n->value = strdup(value);
}

static void erase_box(void)
{
    CHECK(widget_battery_display_erase() == ESP_OK);
    settle();
}

/* A fresh draw of the box, then the data update. Returns the result of the data update. */
static esp_err_t fresh(int w, int h, const char *show_voltage, kind_t kind, float pct, float volt)
{
    if (g_widget.lv_obj != NULL)
        erase_box();
    g_widget.width = (uint16_t)w;
    g_widget.height = (uint16_t)h;
    set_config(show_voltage);
    provider_script(kind, pct, volt);
    CHECK(widget_battery_display_draw(g_screen) == ESP_OK);
    CHECK(widget_is_drawn(&g_widget));
    esp_err_t r = widget_battery_display_update_data();
    settle();
    return r;
}

/* ------------------------------------------------------------------ what the objects say */

#define SEL (LV_PART_MAIN | LV_STATE_DEFAULT)

typedef struct {
    int         x, y, w, h;         /* w, h: 0 = not checked */
    const lv_font_t *font;
    const char  *text;              /* NULL: not a label */
    bool        hidden;
    bool        white;              /* ink white (inverse video) */
} obj_want_t;

static bool is_hidden(lv_obj_t *o) { return lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN); }

static void check_obj(lv_obj_t *o, const obj_want_t *x, const char *what)
{
    int before = g_failed;

    CHECK(is_hidden(o) == x->hidden);
    if (!x->hidden)
    {
        CHECK_INT(lv_obj_get_x(o), x->x);
        CHECK_INT(lv_obj_get_y(o), x->y);
        if (x->w)
            CHECK_INT(lv_obj_get_width(o), x->w);
        if (x->h)
            CHECK_INT(lv_obj_get_height(o), x->h);
        if (x->text != NULL)
        {
            CHECK_STR(lv_label_get_text(o), x->text);
            CHECK(lv_obj_get_style_text_font(o, SEL) == x->font);
            lv_color_t c = lv_obj_get_style_text_color(o, SEL);
            CHECK(lv_color_eq(c, x->white ? lv_color_white() : lv_color_black()));
        }
        else
        {
            lv_color_t c = lv_obj_get_style_bg_color(o, SEL);
            CHECK(lv_color_eq(c, x->white ? lv_color_white() : lv_color_black()));
            CHECK_INT(lv_obj_get_style_bg_opa(o, SEL), LV_OPA_COVER);
        }
    }
    if (g_failed != before)
        printf("  (object: %s)\n", what);
}

typedef enum { ST_DATA, ST_NODATA, ST_LOW, ST_ERR, ST_COUNT } state_t;
static const char *const state_suffix[ST_COUNT] = { "", "_nodata", "_low", "_err" };

typedef struct {
    const char *name;               /* the base of the file names of the design: mini, s, s_nov, m, m_nov */
    int w, h;
    const char *show_voltage;       /* the value of the setting */
    battery_display_class_t cls;
    bool volt;                      /* the voltage label and the rule are drawn */
} variant_t;

static const variant_t variants[] = {
    { "mini",   114,  44, "true",  BATTERY_DISPLAY_MINI, false },
    { "s",      150, 100, "true",  BATTERY_DISPLAY_S,    true  },
    { "s_nov",  150, 100, "false", BATTERY_DISPLAY_S,    false },
    { "m",      250, 140, "true",  BATTERY_DISPLAY_M,    true  },
    { "m_nov",  250, 140, "false", BATTERY_DISPLAY_M,    false },
};

/* The numbers of the SPEC for each variant: positions and fonts of the three elements and the sizes of the label boxes the SPEC gives
 * (a width of 0 = the SPEC does not give it for this state). Copied from the tables of 8.6, not computed. */
typedef struct {
    int icon_x, icon_y, icon_w, icon_h;
    const lv_font_t *icon_font;
    int pct_x, pct_y, pct_h;
    int pct_w[ST_COUNT];            /* data, nodata, low, err */
    const lv_font_t *pct_font;
    int volt_x, volt_y, volt_h;
    int volt_w[ST_COUNT];
    const lv_font_t *volt_font;
    int rule_x, rule_y, rule_w, rule_h;
} spec_t;

static spec_t spec_for(int variant)
{
    switch (variant)
    {
    case 0: return (spec_t){ 10, 8, 24, 25, &symbol_nerdfont_24, 41, 5, 28, { 46, 36, 0, 44 }, &roboto_bold_24, 0, 0, 0, { 0 }, NULL, 0, 0, 0, 0 };
    case 1: return (spec_t){ 16, 18, 32, 33, &symbol_nerdfont_32, 56, 15, 37, { 60, 50, 0, 0 }, &roboto_bold_32,
                             15, 52, 26, { 56, 26, 0, 26 }, &roboto_reg_22, 0, 0, 0, 0 };
    case 2: return (spec_t){ 16, 32, 32, 33, &symbol_nerdfont_32, 56, 29, 37, { 60, 50, 0, 0 }, &roboto_bold_32, 0, 0, 0, { 0 }, NULL, 0, 0, 0, 0 };
    case 3: return (spec_t){ 16, 15, 48, 50, &symbol_nerdfont_48, 77, 1, 76, { 121, 97, 0, 118 }, &roboto_bold_64,
                             15, 96, 30, { 63, 29, 0, 29 }, &roboto_reg_24, 16, 82, 218, 2 };
    default: return (spec_t){ 16, 44, 48, 50, &symbol_nerdfont_48, 77, 30, 76, { 121, 97, 0, 118 }, &roboto_bold_64, 0, 0, 0, { 0 }, NULL, 0, 0, 0, 0 };
    }
}

/* What each state reads, and shows */
static void state_reading(state_t st, kind_t *kind, float *pct, float *volt, const char **pct_text, const char **volt_text,
        const char **glyph, bool *inverted)
{
    *inverted = false;
    switch (st)
    {
    case ST_DATA:   *kind = R_DATA; *pct = 86.0f; *volt = 4.03f; *pct_text = "86%"; *volt_text = "4.03V"; *glyph = "\xEF\x89\x80"; break;
    case ST_NODATA: *kind = R_NONE; *pct = 0.0f; *volt = 0.0f; *pct_text = "--%"; *volt_text = "--V"; *glyph = "\xEF\x89\x84"; break;
    case ST_LOW:    *kind = R_DATA; *pct = 12.0f; *volt = 3.14f; *pct_text = "12%"; *volt_text = "3.14V"; *glyph = "\xEF\x89\x84"; *inverted = true; break;
    default:        *kind = R_ERROR; *pct = 0.0f; *volt = 0.0f; *pct_text = "ERR"; *volt_text = "--V"; *glyph = "\xEF\x89\x84"; break;
    }
}

static void check_variant(int vi, state_t st)
{
    const variant_t *v = &variants[vi];
    const spec_t sp = spec_for(vi);
    kind_t kind;
    float pct, volt;
    const char *pct_text, *volt_text, *glyph;
    bool inverted;
    char what[80];

    state_reading(st, &kind, &pct, &volt, &pct_text, &volt_text, &glyph, &inverted);
    snprintf(what, sizeof what, "%s%s", v->name, state_suffix[st]);

    log_reset();
    esp_err_t r = fresh(v->w, v->h, v->show_voltage, kind, pct, volt);
    CHECK((r == ESP_OK) == (st == ST_DATA || st == ST_LOW));

    battery_display_t *c = (battery_display_t *)g_widget.child;
    CHECK(c != NULL);
    if (c == NULL)
        return;

    obj_want_t icon = { sp.icon_x, sp.icon_y, sp.icon_w, sp.icon_h, sp.icon_font, glyph, false, inverted };
    check_obj(c->icon_label, &icon, what);

    obj_want_t p = { sp.pct_x, sp.pct_y, sp.pct_w[st], sp.pct_h, sp.pct_font, pct_text, false, inverted };
    check_obj(c->pct_label, &p, what);

    obj_want_t vt = { sp.volt_x, sp.volt_y, sp.volt_w[st], sp.volt_h, sp.volt_font, volt_text, !v->volt, inverted };
    check_obj(c->voltage_label, &vt, what);

    obj_want_t rule = { sp.rule_x, sp.rule_y, sp.rule_w, sp.rule_h, NULL, NULL, !v->volt || v->cls != BATTERY_DISPLAY_M, inverted };
    check_obj(c->rule, &rule, what);

    /* the box: transparent normally, black over its whole area under 15 % */
    CHECK_INT(lv_obj_get_style_bg_opa(g_widget.lv_obj, SEL), inverted ? LV_OPA_COVER : LV_OPA_TRANSP);
    CHECK_INT(lv_obj_get_width(g_widget.lv_obj), v->w);
    CHECK_INT(lv_obj_get_height(g_widget.lv_obj), v->h);
    CHECK_INT(lv_obj_get_x(g_widget.lv_obj), BOX_X);

    /* the log: one line for a reading, a warning for the others, never a value of anything else */
    if (st == ST_DATA || st == ST_LOW)
        CHECK(log_count("Battery: ") == 1 && log_count("W (") == 0);
    else
        CHECK(log_count("W (") == 1);

    /* the pixels: frame of 4 px black on the right and at the bottom; inverse video black everywhere under the ink */
    snapshot(&g_bm_a, v->w, v->h);
    write_pbm(what, &g_bm_a);
    CHECK_INT(black_count(&g_bm_a, v->w - 4, 0, v->w, v->h), 4 * v->h);
    CHECK_INT(black_count(&g_bm_a, 0, v->h - 4, v->w, v->h), 4 * v->w);
    if (inverted)
    {
        int white = (v->w * v->h) - black_count(&g_bm_a, 0, 0, v->w, v->h);
        CHECK(white > 100);                                         /* the text is there, in white */
        CHECK_INT(black_count(&g_bm_a, 0, 0, v->w, 3), 3 * v->w);   /* the top rows are black: nothing is cut off */
    }
    else
    {
        /* white paper around the ink: the corners of the content area are blank */
        CHECK_INT(black_count(&g_bm_a, 0, 0, 6, 6), 0);
        CHECK_INT(black_count(&g_bm_a, v->w - 10, 0, v->w - 4, 6), 0);
    }
}

/* ------------------------------------------------------------------ the transitions of a living widget */

static void fresh_bitmap(bitmap_t *b, int w, int h, const char *sv, kind_t kind, float pct, float volt)
{
    fresh(w, h, sv, kind, pct, volt);
    snapshot(b, w, h);
}

/* The picture of a state drawn from scratch, kept: the widgets that go through transitions are compared with it. Not the widget: calling this
 * erases it. */
static const bitmap_t *reference(int w, int h, const char *sv, int low)
{
    static bitmap_t cache[4][2][2];
    static bool done[4][2][2];
    const int cls = (w == 114) ? 0 : (w == 150 ? 1 : (w == 250 ? 2 : 3));
    const int sx = strcmp(sv, "false") == 0;

    if (!done[cls][sx][low])
    {
        fresh(w, h, sv, R_DATA, low ? 12.0f : 86.0f, low ? 3.14f : 4.03f);
        snapshot(&cache[cls][sx][low], w, h);
        done[cls][sx][low] = true;
    }
    return &cache[cls][sx][low];
}

static void test_transitions(void)
{
    /* reading -> low -> reading -> none -> error -> reading on the same widget: the inverse video and the glyph come and go */
    const int sizes[3][2] = { { 114, 44 }, { 150, 100 }, { 250, 140 } };
    static bitmap_t fresh_ok, fresh_low, fresh_none, fresh_err;

    for (int k = 0; k < 3; k++)
    {
        const int w = sizes[k][0], h = sizes[k][1];

        fresh_bitmap(&fresh_ok, w, h, "true", R_DATA, 86.0f, 4.03f);
        fresh_bitmap(&fresh_low, w, h, "true", R_DATA, 12.0f, 3.14f);
        fresh_bitmap(&fresh_none, w, h, "true", R_NONE, 0, 0);
        fresh_bitmap(&fresh_err, w, h, "true", R_ERROR, 0, 0);
        CHECK(!same_bitmap(&fresh_ok, &fresh_low));
        CHECK(!same_bitmap(&fresh_ok, &fresh_none));
        CHECK(!same_bitmap(&fresh_none, &fresh_err));

        /* one widget, the readings one after the other */
        fresh(w, h, "true", R_DATA, 86.0f, 4.03f);
        const struct { kind_t kind; float pct, volt; const bitmap_t *want; } steps[] = {
            { R_DATA, 12.0f, 3.14f, &fresh_low },
            { R_DATA, 86.0f, 4.03f, &fresh_ok },
            { R_NONE, 0, 0, &fresh_none },
            { R_ERROR, 0, 0, &fresh_err },
            { R_DATA, 12.0f, 3.14f, &fresh_low },
            { R_NONE, 0, 0, &fresh_none },
            { R_DATA, 86.0f, 4.03f, &fresh_ok },
        };
        for (size_t i = 0; i < sizeof steps / sizeof steps[0]; i++)
        {
            provider_script(steps[i].kind, steps[i].pct, steps[i].volt);
            widget_battery_display_update_data();
            settle();
            snapshot(&g_bm_a, w, h);
            CHECK(same_bitmap(&g_bm_a, steps[i].want));
            if (!same_bitmap(&g_bm_a, steps[i].want))
                printf("  (transition %dx%d, step %zu)\n", w, h, i);
        }
    }

    /* The glyph follows the thresholds on a living widget: 100, 70, 69, 35, 34, 15, 14 */
    {
        const struct { float pct; const char *glyph; } t[] = {
            { 100.0f, "\xEF\x89\x80" }, { 70.0f, "\xEF\x89\x80" }, { 69.0f, "\xEF\x89\x82" }, { 35.0f, "\xEF\x89\x82" },
            { 34.0f, "\xEF\x89\x83" }, { 15.0f, "\xEF\x89\x83" }, { 14.0f, "\xEF\x89\x84" }, { 0.0f, "\xEF\x89\x84" },
        };
        fresh(150, 100, "true", R_DATA, 100.0f, 4.2f);
        battery_display_t *c = (battery_display_t *)g_widget.child;
        for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
        {
            provider_script(R_DATA, t[i].pct, 3.8f);
            widget_battery_display_update_data();
            CHECK_STR(lv_label_get_text(c->icon_label), t[i].glyph);
            CHECK_INT(lv_obj_get_style_bg_opa(g_widget.lv_obj, SEL), t[i].pct < 15.0f ? LV_OPA_COVER : LV_OPA_TRANSP);
        }
    }

    /* The size changes through a PUT: update() redoes the layout and the class, from what the widget holds (no new reading). Down and up
     * the three classes (and a box with no frame), with and without the voltage, normal and low: after each resize the picture is the
     * very same as a fresh draw at that size. The references are drawn first, then ONE widget goes through the whole path. */
    {
        const int path[][2] = { { 114, 44 }, { 150, 100 }, { 250, 140 }, { 150, 100 }, { 114, 44 }, { 250, 140 }, { 114, 44 }, { 480, 320 }, { 150, 100 },
                                { 250, 140 }, { 480, 320 }, { 114, 44 } };
        const char *svs[2] = { "true", "false" };

        for (int low = 0; low < 2; low++)
            for (int sv = 0; sv < 2; sv++)
            {
                const float pct = low ? 12.0f : 86.0f, volt = low ? 3.14f : 4.03f;

                for (size_t i = 0; i < sizeof path / sizeof path[0]; i++)
                    reference(path[i][0], path[i][1], svs[sv], low);

                fresh(path[0][0], path[0][1], svs[sv], R_DATA, pct, volt);
                for (size_t i = 1; i < sizeof path / sizeof path[0]; i++)
                {
                    const int w = path[i][0], h = path[i][1];
                    const int calls = g_provider_calls;

                    g_widget.width = (uint16_t)w;
                    g_widget.height = (uint16_t)h;
                    CHECK(widget_battery_display_update() == ESP_OK);
                    settle();
                    CHECK_INT(g_provider_calls, calls);                 /* the layout is redone alone: the provider is not asked */
                    snapshot(&g_bm_a, w, h);
                    const bitmap_t *want = reference(w, h, svs[sv], low);
                    CHECK(same_bitmap(&g_bm_a, want));
                    if (!same_bitmap(&g_bm_a, want))
                        printf("  (resize to %dx%d, sv=%s, low=%d, step %zu)\n", w, h, svs[sv], low, i);
                }
            }
    }

    /* The setting changes through a PUT (config of the widget, then update()): the voltage and the rule appear and disappear, the row
     * is centred or anchored, with no new reading. Every end state is the picture of a fresh draw. */
    for (int k = 1; k < 3; k++)
    {
        const int w = sizes[k][0], h = sizes[k][1];
        for (int low = 0; low < 2; low++)
        {
            const float pct = low ? 12.0f : 86.0f, volt = low ? 3.14f : 4.03f;
            const bitmap_t *want_true = reference(w, h, "true", low);
            const bitmap_t *want_false = reference(w, h, "false", low);
            CHECK(!same_bitmap(want_true, want_false));

            fresh(w, h, "true", R_DATA, pct, volt);
            const char *seq[] = { "false", "true", "false", "true", "yes", "false", "", "false", "0" };
            for (size_t i = 0; i < sizeof seq / sizeof seq[0]; i++)
            {
                set_config_value("show_voltage", seq[i]);
                CHECK(widget_battery_display_update() == ESP_OK);
                settle();
                snapshot(&g_bm_a, w, h);
                const bitmap_t *want = strcmp(seq[i], "false") == 0 ? want_false : want_true;
                CHECK(same_bitmap(&g_bm_a, want));
                if (!same_bitmap(&g_bm_a, want))
                    printf("  (setting \"%s\" on %dx%d low=%d)\n", seq[i], w, h, low);
            }
        }
    }

    /* MINI ignores the setting: false, true, a missing key, a strange value are all the same picture */
    {
        static bitmap_t ref;
        fresh_bitmap(&ref, 114, 44, "true", R_DATA, 86.0f, 4.03f);
        const char *vals[] = { "false", "true", "banana", "", NULL };
        for (size_t i = 0; i < sizeof vals / sizeof vals[0]; i++)
        {
            fresh_bitmap(&g_bm_a, 114, 44, vals[i], R_DATA, 86.0f, 4.03f);
            CHECK(same_bitmap(&g_bm_a, &ref));
        }
    }

    /* Every value of the setting but "false" (and a missing key) shows the voltage: the same picture as "true", in S and in M */
    for (int k = 1; k < 3; k++)
    {
        static bitmap_t ref;
        const int w = sizes[k][0], h = sizes[k][1];
        fresh_bitmap(&ref, w, h, "true", R_DATA, 86.0f, 4.03f);
        const char *vals[] = { "", "True", "FALSE", "False", "0", "no", "1", "banana", " false", NULL };
        for (size_t i = 0; i < sizeof vals / sizeof vals[0]; i++)
        {
            fresh_bitmap(&g_bm_a, w, h, vals[i], R_DATA, 86.0f, 4.03f);
            CHECK(same_bitmap(&g_bm_a, &ref));
            if (!same_bitmap(&g_bm_a, &ref))
                printf("  (value \"%s\" on %dx%d)\n", vals[i] ? vals[i] : "(no key)", w, h);
        }
    }
}

/* ------------------------------------------------------------------ the other cases */

static void test_lifecycle(void)
{
    /* before any draw: the data update and the layout update have nothing to work on, and say so */
    if (g_widget.lv_obj != NULL)
        erase_box();
    CHECK(g_widget.lv_obj == NULL && g_widget.child == NULL);
    CHECK(widget_battery_display_update_data() == ESP_FAIL);
    CHECK(widget_battery_display_update() == ESP_FAIL);
    CHECK(widget_battery_display_erase() == ESP_OK);            /* nothing to erase is not an error */

    /* draw, erase: both pointers go (the next data update must not touch freed objects), and twice is harmless */
    fresh(150, 100, "true", R_DATA, 86.0f, 4.03f);
    CHECK(g_widget.lv_obj != NULL && g_widget.child != NULL);
    CHECK(widget_battery_display_erase() == ESP_OK);
    CHECK(g_widget.lv_obj == NULL && g_widget.child == NULL);
    CHECK(!widget_is_drawn(&g_widget));
    CHECK(widget_battery_display_update_data() == ESP_FAIL);
    CHECK(widget_battery_display_update() == ESP_FAIL);
    CHECK(widget_battery_display_erase() == ESP_OK);
    settle();

    /* the first draw, before any reading: "--%" and "--V" on the empty battery, in every class */
    for (size_t i = 0; i < sizeof variants / sizeof variants[0]; i++)
    {
        g_widget.width = (uint16_t)variants[i].w;
        g_widget.height = (uint16_t)variants[i].h;
        set_config(variants[i].show_voltage);
        CHECK(widget_battery_display_draw(g_screen) == ESP_OK);
        battery_display_t *c = (battery_display_t *)g_widget.child;
        CHECK_STR(lv_label_get_text(c->pct_label), "--%");
        CHECK_STR(lv_label_get_text(c->voltage_label), "--V");
        CHECK_STR(lv_label_get_text(c->icon_label), "\xEF\x89\x84");
        settle();
        snapshot(&g_bm_a, variants[i].w, variants[i].h);
        provider_script(R_NONE, 0, 0);
        widget_battery_display_update_data();                   /* no reading: the same picture as before the first update */
        settle();
        snapshot(&g_bm_b, variants[i].w, variants[i].h);
        CHECK(same_bitmap(&g_bm_a, &g_bm_b));
        erase_box();
    }

    /* an answer with no percentage in it is no measurement: "--%", a failure, never a made-up 0 % (and not inverted) */
    log_reset();
    CHECK(fresh(150, 100, "true", R_NOPCT, 0, 3.9f) == ESP_FAIL);
    {
        battery_display_t *c = (battery_display_t *)g_widget.child;
        CHECK_STR(lv_label_get_text(c->pct_label), "--%");
        CHECK_STR(lv_label_get_text(c->voltage_label), "--V");
        CHECK_INT(lv_obj_get_style_bg_opa(g_widget.lv_obj, SEL), LV_OPA_TRANSP);
        CHECK(log_count("no battery_pct") == 1);
    }

    /* a reading with no voltage in it: the percentage is there, "--V" */
    {
        provider_script(R_DATA, 55.0f, 3.9f);
        g_data.count = 1;                                       /* only battery_pct */
        CHECK(widget_battery_display_update_data() == ESP_OK);
        battery_display_t *c = (battery_display_t *)g_widget.child;
        CHECK_STR(lv_label_get_text(c->pct_label), "55%");
        CHECK_STR(lv_label_get_text(c->voltage_label), "--V");
    }

    /* the provider named by the internal setting `data_source`; with the key missing it is "battery" */
    {
        widget_config_list_free(g_widget.config);
        g_widget.config = NULL;                                 /* no settings at all */
        provider_script(R_DATA, 61.0f, 3.95f);
        CHECK(widget_battery_display_update_data() == ESP_OK);
        battery_display_t *c = (battery_display_t *)g_widget.child;
        CHECK_STR(lv_label_get_text(c->pct_label), "61%");
        CHECK_STR(lv_label_get_text(c->voltage_label), "3.95V");    /* no show_voltage: the voltage is shown */
        CHECK(!is_hidden(c->voltage_label));
        set_config("true");
        set_config_value("data_source", "nothing");
        log_reset();
        CHECK(widget_battery_display_update_data() == ESP_FAIL);
        CHECK_STR(lv_label_get_text(c->pct_label), "--%");
        CHECK(log_count("not found") == 1);
    }
    erase_box();

    /* a box with no frame (480 x 320 and more): no frame pixels, the row without a voltage centred on the whole height */
    fresh(480, 320, "false", R_DATA, 86.0f, 4.03f);
    {
        battery_display_t *c = (battery_display_t *)g_widget.child;
        CHECK_INT(lv_obj_get_y(c->pct_label), (320 - BATTERY_DISPLAY_M_PCT_H) / 2);
        snapshot(&g_bm_a, 480, 320);
        CHECK_INT(black_count(&g_bm_a, 476, 0, 480, 320), 0);
        CHECK_INT(black_count(&g_bm_a, 0, 316, 480, 320), 0);
        write_pbm("m_big_nov", &g_bm_a);
    }
    erase_box();
}

/* The fonts the layout is made for are the ones of the firmware: line heights of the design (the model keeps them as constants) */
static void test_fonts(void)
{
    CHECK_INT(lv_font_get_line_height(&roboto_bold_24), BATTERY_DISPLAY_MINI_PCT_H);
    CHECK_INT(lv_font_get_line_height(&roboto_bold_32), BATTERY_DISPLAY_S_PCT_H);
    CHECK_INT(lv_font_get_line_height(&roboto_bold_64), BATTERY_DISPLAY_M_PCT_H);
    CHECK_INT(lv_font_get_line_height(&roboto_reg_22), 26);
    CHECK_INT(lv_font_get_line_height(&roboto_reg_24), 30);
    CHECK_INT(lv_font_get_line_height(&symbol_nerdfont_24), 25);
    CHECK_INT(lv_font_get_line_height(&symbol_nerdfont_32), 33);
    CHECK_INT(lv_font_get_line_height(&symbol_nerdfont_48), 50);

    /* the four glyphs exist in the three icon fonts (a missing one would be drawn as a square, or freeze the LVGL task: the fonts are
     * their own fallback) */
    const lv_font_t *icons[3] = { &symbol_nerdfont_24, &symbol_nerdfont_32, &symbol_nerdfont_48 };
    const uint32_t glyphs[4] = { SIDE_BAR_GLYPH_BAT_FULL, SIDE_BAR_GLYPH_BAT_HALF, SIDE_BAR_GLYPH_BAT_QUARTER, SIDE_BAR_GLYPH_BAT_EMPTY };
    for (int f = 0; f < 3; f++)
        for (int g = 0; g < 4; g++)
        {
            lv_font_glyph_dsc_t d;
            memset(&d, 0, sizeof d);
            CHECK(lv_font_get_glyph_dsc(icons[f], &d, glyphs[g], 0));
            CHECK(d.box_w > 0 && d.box_h > 0 && d.adv_w > 0);
            CHECK(d.resolved_font == icons[f]);                 /* not a fallback */
        }
    /* and the three glyph sizes differ from one another: the font of each size is the one asked for */
    lv_font_glyph_dsc_t d24, d32, d48;
    memset(&d24, 0, sizeof d24); memset(&d32, 0, sizeof d32); memset(&d48, 0, sizeof d48);
    lv_font_get_glyph_dsc(&symbol_nerdfont_24, &d24, SIDE_BAR_GLYPH_BAT_FULL, 0);
    lv_font_get_glyph_dsc(&symbol_nerdfont_32, &d32, SIDE_BAR_GLYPH_BAT_FULL, 0);
    lv_font_get_glyph_dsc(&symbol_nerdfont_48, &d48, SIDE_BAR_GLYPH_BAT_FULL, 0);
    CHECK(d24.box_w == 24 && d32.box_w == 33 && d48.box_w == 48);
}

/* LVGL's memory: a draw and an erase give back everything, and the widget stays small */
static void test_memory(void)
{
    lv_mem_monitor_t m0, m1, m2;

    if (g_widget.lv_obj != NULL)
        erase_box();
    settle();
    lv_mem_monitor(&m0);
    size_t base = m0.total_size - m0.free_size;

    size_t worst = 0;
    for (int i = 0; i < 60; i++)
    {
        const int sizes[3][2] = { { 114, 44 }, { 150, 100 }, { 250, 140 } };
        fresh(sizes[i % 3][0], sizes[i % 3][1], i % 2 ? "true" : "false", R_DATA, (float)(i % 100), 4.0f);
        lv_mem_monitor(&m1);
        size_t used = m1.total_size - m1.free_size - base;
        if (used > worst)
            worst = used;
        erase_box();
    }
    lv_mem_monitor(&m2);
    size_t after = m2.total_size - m2.free_size;
    printf("LVGL memory: %zu bytes in use with no widget, at most %zu bytes more while one is drawn, %zu after 60 draws and erases\n",
            base, worst, after - base);
    CHECK(after - base <= 64);                      /* the pool is back to where it was (a few bytes of caches at most) */
    CHECK(worst < 4096);                            /* four objects and three texts */
}

int main(int argc, char **argv)
{
    g_out = argc > 1 ? argv[1] : NULL;
    setenv("TZ", "UTC", 1);
    tzset();
    lv_init();
    lv_tick_set_cb(tick_ms);
    lv_display_t *disp = lv_display_create(W, H);
    lv_display_set_flush_cb(disp, flush);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_I1);
    lv_display_set_antialiasing(disp, false);
    lv_display_set_buffers(disp, g_buf, NULL, sizeof g_buf, LV_DISPLAY_RENDER_MODE_DIRECT);
    g_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(g_screen, lv_color_white(), LV_PART_MAIN);
    lv_screen_load(g_screen);

    test_fonts();
    printf("  fonts: %d checks so far\n", g_checks);
    for (size_t vi = 0; vi < sizeof variants / sizeof variants[0]; vi++)
        for (int st = 0; st < ST_COUNT; st++)
            check_variant((int)vi, (state_t)st);
    printf("  objects and pixels of the 20 states: %d checks so far\n", g_checks);
    test_transitions();
    printf("  transitions: %d checks so far\n", g_checks);
    test_lifecycle();
    test_memory();

    printf("battery_display render: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
