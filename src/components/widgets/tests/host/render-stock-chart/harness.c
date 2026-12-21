/* Host test and render of the real widget/stock_chart.c on the real LVGL 9.2.2 (the managed component of the tree), with the real fonts,
 * stock_chart_model.c, stock_chart_source.c (real cJSON), widget_frame.c and widget_config_list.c, on the display of the board (800 x 480,
 * I1, direct render, no antialiasing). The network is a script standing in for https_get_dyn(): each request gets the answer the test says.
 *
 * What it checks (design SPEC 8.7): for each class (S 300x140, M 400x200) and each state (data, down, flat, no data), the objects the widget
 * made (position, size, font, text, hidden or not), the 4 px frame, the hatching (one black column every 4 px under the line, from the
 * line to the last row of the rule), the rule. Then the transitions of a living widget: a failed update (key refused, quota, garbage, a
 * short answer, no network, no key) leaves the picture as it was, or "No data" when there was none; a symbol that changes; a resize
 * across the two classes; prices with decimals and prices of any size draw the same curve; fewer than 50 points; a long or non-ASCII
 * symbol; erase and update before draw; the memory of LVGL. Each transition ends on the very same pixels as a fresh draw of the same state.
 * With an out-dir, every state writes <name>.pbm (the box of the widget, P4, 1 = black, the 4 px frame included); compare.py compares
 * them with the images of the design.
 *
 * Usage: harness [out-dir]. Exit status 0 = every check passed. The prices are those of design_series.h (fit_series.py). */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "lvgl.h"
#include "font.h"
#include "icons.h"
#include "widget.h"
#include "widget/stock_chart.h"
#include "widget_frame.h"
#include "HTTPS_request.h"
#include "design_series.h"

#define W 800
#define H 480
#define BOX_X 8
#define BOX_Y 8
#define FRAME 4

static int g_checks, g_failed;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_STR(a, b) do { const char *x_ = (a), *y_ = (b); g_checks++; if (strcmp(x_, y_) != 0) { g_failed++; \
    printf("FAIL %s:%d: %s is \"%s\", wanted \"%s\"\n", __FILE__, __LINE__, #a, x_, y_); } } while (0)
#define CHECK_INT(a, b) do { long x_ = (long)(a), y_ = (long)(b); g_checks++; if (x_ != y_) { g_failed++; \
    printf("FAIL %s:%d: %s is %ld, wanted %ld\n", __FILE__, __LINE__, #a, x_, y_); } } while (0)

static const char *g_out;

/* ------------------------------------------------------------------ the platform */

static char g_log[1 << 15];
static size_t g_log_used;
void harness_log(const char *level, const char *tag, const char *fmt, ...)
{
    va_list ap;
    if (g_log_used + 400 >= sizeof(g_log))
        return;
    g_log_used += (size_t)snprintf(g_log + g_log_used, 60, "%s (%s) ", level, tag);
    va_start(ap, fmt);
    g_log_used += (size_t)vsnprintf(g_log + g_log_used, 330, fmt, ap);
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

static widget_t g_widget = { .type = WIDGET_TYPE_STOCK_CHART, .pos_x = BOX_X, .pos_y = BOX_Y, .width = 300, .height = 140 };
esp_err_t get_widget_by_type(const widget_type_t type, widget_t **w)
{
    if (type != WIDGET_TYPE_STOCK_CHART)
        return ESP_FAIL;
    *w = &g_widget;
    return ESP_OK;
}
bool widget_is_drawn(const widget_t *w) { return w != NULL && w->lv_obj != NULL && w->child != NULL; }

/* The network: what the next request answers. `body` is copied for the caller (the real function mallocs it). */
static struct {
    esp_err_t   err;
    int         status;
    char        *body;
    int         calls;
    char        last_url[400];
} g_http;

static void http_script(esp_err_t err, int status, const char *body)
{
    free(g_http.body);
    g_http.body = body ? strdup(body) : NULL;
    g_http.err = err;
    g_http.status = status;
}

esp_err_t https_get_dyn(const char *url, char **out_buf, int *out_status, int *out_len)
{
    g_http.calls++;
    snprintf(g_http.last_url, sizeof(g_http.last_url), "%s", url);
    *out_buf = g_http.body ? strdup(g_http.body) : NULL;
    *out_status = g_http.status;
    *out_len = g_http.body ? (int)strlen(g_http.body) : 0;
    return g_http.err;
}

/* An answer of GOLD_SILVER_HISTORY: `n` prices given oldest first, written most recent first, with more than 50 entries when the
 * series has them (the source keeps the 50 newest). */
static char *alpha_document(const double *oldest_first, int n, const char *fmt)
{
    char *s = malloc(200 + (size_t)n * 64), *p = s;

    p += sprintf(p, "{\"nominal\":\"currency\",\"interval\":\"daily\",\"data\":[");
    for (int k = 0; k < n; k++)
    {
        char price[48];
        snprintf(price, sizeof price, fmt, oldest_first[n - 1 - k]);
        p += sprintf(p, "%s{\"date\":\"2026-%02d-%02d\",\"price\":\"%s\"}", k ? "," : "", 12 - (k / 28) % 12, 28 - k % 28, price);
    }
    sprintf(p, "]}");
    return s;
}

static void http_series_fmt(const double *oldest_first, int n, const char *fmt)
{
    char *doc = alpha_document(oldest_first, n, fmt);
    http_script(ESP_OK, 200, doc);
    free(doc);
}

static void http_series(const double *oldest_first, int n)
{
    http_series_fmt(oldest_first, n, "%.2f");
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

#define BOX_MAX (780 * 464)       /* the biggest box the tests draw */
typedef struct { int w, h; unsigned char px[BOX_MAX]; } bitmap_t;
static bitmap_t g_bm_a;     /* a snapshot to compare */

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

/* The settings of an instance: the four of the template (symbol, interval, apikey, function). NULL leaves a key out. */
static void set_config(const char *symbol, const char *apikey)
{
    widget_config_list_free(g_widget.config);
    g_widget.config = NULL;
    if (symbol != NULL)
        g_widget.config = widget_config_list_create_node(g_widget.config, "symbol", symbol);
    g_widget.config = widget_config_list_create_node(g_widget.config, "interval", "daily");
    if (apikey != NULL)
        g_widget.config = widget_config_list_create_node(g_widget.config, "apikey", apikey);
    g_widget.config = widget_config_list_create_node(g_widget.config, "function", "GOLD_SILVER_HISTORY");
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
    CHECK(widget_stock_chart_erase() == ESP_OK);
    settle();
}

static stock_chart_t *child(void) { return (stock_chart_t *)g_widget.child; }

/* A fresh draw of the box (no data yet), without the data update. */
static void fresh_draw(int w, int h, const char *symbol, const char *apikey)
{
    if (g_widget.lv_obj != NULL)
        erase_box();
    g_widget.width = (uint16_t)w;
    g_widget.height = (uint16_t)h;
    set_config(symbol, apikey);
    CHECK(widget_stock_chart_draw(g_screen) == ESP_OK);
    CHECK(widget_is_drawn(&g_widget));
    settle();
}

/* A fresh draw, then one data update that is answered with `prices` (n values, oldest first, written with `fmt`). */
static esp_err_t fresh_fmt(int w, int h, const char *symbol, const double *prices, int n, const char *fmt)
{
    fresh_draw(w, h, symbol, "KEY123");
    http_series_fmt(prices, n, fmt);
    esp_err_t r = widget_stock_chart_update_data();
    settle();
    return r;
}

static esp_err_t fresh(int w, int h, const char *symbol, const double *prices, int n)
{
    return fresh_fmt(w, h, symbol, prices, n, "%.2f");
}

/* ------------------------------------------------------------------ what the objects say */

#define SEL (LV_PART_MAIN | LV_STATE_DEFAULT)

static bool is_hidden(lv_obj_t *o) { return lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN); }

static void check_label(lv_obj_t *o, int x, int y, const lv_font_t *font, const char *text, const char *what)
{
    int before = g_failed;

    CHECK(!is_hidden(o));
    CHECK_INT(lv_obj_get_x(o), x);
    CHECK_INT(lv_obj_get_y(o), y);
    CHECK_STR(lv_label_get_text(o), text);
    CHECK(lv_obj_get_style_text_font(o, SEL) == font);
    CHECK(lv_color_eq(lv_obj_get_style_text_color(o, SEL), lv_color_black()));
    if (g_failed != before)
        printf("  (label: %s)\n", what);
}

typedef enum { ST_DATA, ST_DOWN, ST_FLAT, ST_NODATA, ST_COUNT } state_t;
static const char *const state_suffix[ST_COUNT] = { "", "_down", "_flat", "_nodata" };

typedef struct {
    const char *name;               /* s, m: the base of the file names of the design */
    int w, h;
    stock_chart_class_t cls;
} variant_t;

static const variant_t variants[] = {
    { "s", 300, 140, STOCK_CHART_S },
    { "m", 400, 200, STOCK_CHART_M },
};

static const double *design_series(int variant, state_t st)
{
    static const double *const table[2][3] = {
        { design_series_s, design_series_s_down, design_series_s_flat },
        { design_series_m, design_series_m_down, design_series_m_flat },
    };
    return table[variant][st];
}

/* What the design prints for each state (SPEC 8.7 and the images). */
typedef struct { const char *price, *diff; stock_arrow_t arrow; } text_want_t;
static const text_want_t texts[ST_COUNT] = {
    { "4235.60", "+12.40  (+0.29%)", STOCK_ARROW_UP },
    { "4211.80", "-11.40  (-0.27%)", STOCK_ARROW_DOWN },
    { "4230.10", "+0.00  (+0.00%)", STOCK_ARROW_NONE },
    { STOCK_CHART_NODATA_PRICE, "No data", STOCK_ARROW_NONE },
};

static void render_state(int vi, state_t st)
{
    const variant_t *v = &variants[vi];

    if (st == ST_NODATA)
    {
        fresh_draw(v->w, v->h, "XAU", "KEY123");            /* before the first answer */
    }
    else
    {
        CHECK(fresh(v->w, v->h, "XAU", design_series(vi, st), 50) == ESP_OK);
    }
}

static void check_state(int vi, state_t st)
{
    const variant_t *v = &variants[vi];
    char name[32];
    stock_chart_layout_t l;
    const text_want_t *t = &texts[st];

    snprintf(name, sizeof name, "%s%s", v->name, state_suffix[st]);
    render_state(vi, st);
    stock_chart_layout(v->w, v->h, &l);
    CHECK(l.cls == v->cls);

    stock_chart_t *c = child();
    const lv_font_t *sym_font = l.symbol_px == 28 ? &roboto_bold_28 : &roboto_bold_22;
    const lv_font_t *small_font = l.timeframe_px == 18 ? &roboto_reg_18 : &roboto_reg_16;
    const lv_font_t *price_font = l.price_px == 48 ? &roboto_bold_48 : &roboto_bold_32;
    const lv_font_t *icon_font = l.arrow_px == 32 ? &symbol_nerdfont_32 : &symbol_nerdfont_24;

    check_label(c->symbol_label, l.symbol_x, l.symbol_y, sym_font, "XAU", name);
    check_label(c->timeframe_label, stock_chart_timeframe_x(&l, lv_obj_get_width(c->symbol_label)), l.timeframe_y, small_font, "1D", name);
    check_label(c->diff_label, lv_obj_get_x(c->diff_label), l.diff_y, small_font, t->diff, name);
    check_label(c->price_label, l.price_x, l.price_y, price_font, t->price, name);
    if (t->arrow == STOCK_ARROW_NONE)
    {
        CHECK(is_hidden(c->arrow_label));
    }
    else
    {
        check_label(c->arrow_label, stock_chart_arrow_x(&l, lv_obj_get_width(c->price_label)), l.arrow_y, icon_font,
                t->arrow == STOCK_ARROW_UP ? ICON_SYSTEM_TRIANGLE_UP : ICON_SYSTEM_TRIANGLE_DOWN, name);
    }
    CHECK(is_hidden(c->chart) == (st == ST_NODATA));
    CHECK_INT(lv_obj_get_x(c->chart), l.chart_x);
    CHECK_INT(lv_obj_get_y(c->chart), l.chart_y);
    CHECK_INT(lv_obj_get_width(c->chart), l.chart_w);
    CHECK_INT(lv_obj_get_height(c->chart), l.curve_h);
    CHECK(!is_hidden(c->base));
    CHECK_INT(lv_obj_get_x(c->base), l.base_x);
    CHECK_INT(lv_obj_get_y(c->base), l.base_y);
    CHECK_INT(lv_obj_get_width(c->base), l.base_w);
    CHECK_INT(lv_obj_get_height(c->base), l.base_h);
    CHECK(lv_color_eq(lv_obj_get_style_bg_color(c->base, SEL), lv_color_black()));
    CHECK_INT(lv_obj_get_style_bg_opa(c->base, SEL), LV_OPA_COVER);

    /* the variation is anchored by its ink 16 px from the right edge: its box ends left of the chart end */
    CHECK(lv_obj_get_x(c->diff_label) + lv_obj_get_width(c->diff_label) <= v->w - STOCK_CHART_MARGIN + 4);
    /* "1D" never touches the variation */
    CHECK(lv_obj_get_x(c->timeframe_label) + lv_obj_get_width(c->timeframe_label) + l.header_gap <= lv_obj_get_x(c->diff_label) + 4);

    snapshot(&g_bm_a, v->w, v->h);
    write_pbm(name, &g_bm_a);

    /* the frame: 4 px black on the right and at the bottom, nothing else at the border */
    CHECK_INT(black_count(&g_bm_a, v->w - FRAME, 0, v->w, v->h), FRAME * v->h);
    CHECK_INT(black_count(&g_bm_a, 0, v->h - FRAME, v->w, v->h), FRAME * v->w);
    CHECK_INT(black_count(&g_bm_a, 0, 0, v->w - FRAME, 1), 0);      /* no top or left border */
    CHECK_INT(black_count(&g_bm_a, 0, 0, 1, v->h - FRAME), 0);

    /* the rule: the last two rows of the chart box, the width of the chart, black from x = 16 to w - 16 */
    for (int y = l.base_y; y < l.base_y + l.base_h; y++)
        CHECK_INT(black_count(&g_bm_a, l.base_x, y, l.base_x + l.base_w, y + 1), l.base_w);
    CHECK_INT(black_count(&g_bm_a, 0, l.base_y, l.base_x, l.base_y + l.base_h), 0);
    CHECK_INT(black_count(&g_bm_a, l.base_x + l.base_w, l.base_y, v->w - FRAME, l.base_y + l.base_h), 0);

    if (st == ST_NODATA)
    {
        /* nothing between the price and the rule: no curve, no hatching */
        CHECK_INT(black_count(&g_bm_a, 0, l.chart_y, v->w - FRAME, l.base_y), 0);
        return;
    }

    /* the curve: every column of the chart has the line (2 or 3 rows, more on a steep segment), the hatching columns run from the line
     * to the last row of the rule; no ink between the line and the rule on the other columns */
    int hatch_cols = 0, line_cols = 0;
    for (int dx = 0; dx < l.chart_w; dx++)
    {
        const int x = l.chart_x + dx;
        int top = -1, bottom = -1, ink = 0;

        for (int y = l.chart_y; y < l.base_y; y++)
            if (g_bm_a.px[y * v->w + x])
            {
                if (top < 0)
                    top = y;
                bottom = y;
                ink++;
            }
        CHECK(top >= 0);                                /* a line in every column */
        if (top < 0)
            continue;
        if (dx % STOCK_CHART_HATCH_STEP == 0)
        {
            hatch_cols++;
            CHECK_INT(ink, l.base_y - top);             /* continuous from the line down to the rule */
        }
        else
        {
            line_cols++;
            CHECK(bottom - top + 1 == ink);             /* the line is one run, no gap */
            CHECK(ink >= STOCK_CHART_LINE_WIDTH);
            CHECK(ink <= STOCK_CHART_LINE_WIDTH + 12);  /* a steep segment, never a wall */
        }
        CHECK(top >= l.chart_y);
        CHECK(bottom < l.base_y);
    }
    CHECK_INT(hatch_cols, (l.chart_w + STOCK_CHART_HATCH_STEP - 1) / STOCK_CHART_HATCH_STEP);
    CHECK(line_cols > 0);
    /* nothing outside the chart box between the header and the rule: the first and the last 16 px stay white above the rule */
    CHECK_INT(black_count(&g_bm_a, 0, l.chart_y, l.chart_x, l.base_y), 0);
    CHECK_INT(black_count(&g_bm_a, l.chart_x + l.chart_w, l.chart_y, v->w - FRAME, l.base_y), 0);
}

/* ------------------------------------------------------------------ the transitions */

static void fail_http(const char *what, esp_err_t err, int status, const char *body)
{
    http_script(err, status, body);
    log_reset();
    esp_err_t r = widget_stock_chart_update_data();
    settle();
    CHECK(r == ESP_OK);             /* the update manager must not take a failed fetch for "no data": the kept numbers stay on the screen */
    if (r != ESP_OK)
        printf("  (failure: %s)\n", what);
}

static void test_failures(void)
{
    static bitmap_t data_ref, nodata_ref;
    const char *bad_docs[] = {
        "{\"Note\":\"Thank you for using Alpha Vantage! Our standard API rate limit is 25 requests per day.\"}",
        "{\"Information\":\"The demo API key is for demo purposes only.\"}",
        "{\"Error Message\":\"Invalid API call. Please retry or visit the documentation.\"}",
        "{\"data\":[]}",
        "{\"data\":[{\"date\":\"2026-12-19\",\"price\":\"4235.60\"}]}",            /* one point: no curve */
        "{\"data\":[{\"date\":\"2026-12-19\",\"price\":\".\"},{\"date\":\"2026-12-18\",\"price\":\".\"}]}",
        "{\"nope\":1}",
        "[1,2,3]",
        "not json at all",
        "",
        "{\"data\":\"x\"}",
    };

    for (int vi = 0; vi < 2; vi++)
    {
        const variant_t *v = &variants[vi];

        render_state(vi, ST_DATA);
        snapshot(&data_ref, v->w, v->h);
        render_state(vi, ST_NODATA);
        snapshot(&nodata_ref, v->w, v->h);

        /* DEFECT 1: whatever comes back, the picture that was there stays (the numbers already shown) */
        for (size_t i = 0; i < sizeof bad_docs / sizeof bad_docs[0]; i++)
        {
            CHECK(fresh(v->w, v->h, "XAU", design_series(vi, ST_DATA), 50) == ESP_OK);
            fail_http(bad_docs[i], ESP_OK, 200, bad_docs[i]);
            snapshot(&g_bm_a, v->w, v->h);
            CHECK(same_bitmap(&g_bm_a, &data_ref));
            CHECK(!is_hidden(child()->chart));
            CHECK(log_count("numbers already shown stay") == 1);
            if (!same_bitmap(&g_bm_a, &data_ref))
                printf("  (document %zu on %s)\n", i, v->name);

            /* and the same failure with no data before it: "No data", never a made-up curve or a placeholder price */
            fresh_draw(v->w, v->h, "XAU", "KEY123");
            fail_http(bad_docs[i], ESP_OK, 200, bad_docs[i]);
            snapshot(&g_bm_a, v->w, v->h);
            CHECK(same_bitmap(&g_bm_a, &nodata_ref));
            CHECK(is_hidden(child()->chart));
            CHECK_STR(lv_label_get_text(child()->price_label), STOCK_CHART_NODATA_PRICE);
            CHECK_STR(lv_label_get_text(child()->diff_label), "No data");
            CHECK(log_count("no data to show") == 1);
        }

        /* the transport and the statuses */
        const struct { esp_err_t err; int status; const char *body; const char *log; } net[] = {
            { ESP_FAIL, 0, NULL, "no network" },
            { ESP_FAIL, 0, "{\"data\":[]}", "no network" },
            { ESP_OK, 500, NULL, "no network" },
            { ESP_OK, 503, "<html>", "no network" },
            { ESP_OK, 429, "{\"Note\":\"x\"}", "quota reached" },
            { ESP_OK, 401, "{}", "refused" },
            { ESP_OK, 403, "", "refused" },
            { ESP_OK, 403, NULL, "refused" },
            { ESP_OK, 404, "{}", "refused" },
        };
        for (size_t i = 0; i < sizeof net / sizeof net[0]; i++)
        {
            CHECK(fresh(v->w, v->h, "XAU", design_series(vi, ST_DATA), 50) == ESP_OK);
            fail_http(net[i].log, net[i].err, net[i].status, net[i].body);
            snapshot(&g_bm_a, v->w, v->h);
            CHECK(same_bitmap(&g_bm_a, &data_ref));
            CHECK(log_count(net[i].log) >= 1);
            if (log_count(net[i].log) < 1)
                printf("  (net case %zu, log: %s)\n", i, g_log);
        }

        /* the answer that comes back later is shown (nodata -> data) and equals a fresh draw */
        fresh_draw(v->w, v->h, "XAU", "KEY123");
        fail_http("down", ESP_FAIL, 0, NULL);
        http_series(design_series(vi, ST_DATA), 50);
        CHECK(widget_stock_chart_update_data() == ESP_OK);
        settle();
        snapshot(&g_bm_a, v->w, v->h);
        CHECK(same_bitmap(&g_bm_a, &data_ref));

        /* a good answer replaces a good answer: down, flat, up, flat, down, each ends on the picture of a fresh draw */
        static bitmap_t refs[ST_COUNT];
        for (int st = ST_DATA; st <= ST_FLAT; st++)
        {
            render_state(vi, (state_t)st);
            snapshot(&refs[st], v->w, v->h);
        }
        CHECK(fresh(v->w, v->h, "XAU", design_series(vi, ST_DATA), 50) == ESP_OK);
        const state_t path[] = { ST_DOWN, ST_FLAT, ST_DATA, ST_FLAT, ST_DOWN, ST_DATA };
        for (size_t i = 0; i < sizeof path / sizeof path[0]; i++)
        {
            http_series(design_series(vi, path[i]), 50);
            CHECK(widget_stock_chart_update_data() == ESP_OK);
            settle();
            snapshot(&g_bm_a, v->w, v->h);
            CHECK(same_bitmap(&g_bm_a, &refs[path[i]]));
            if (!same_bitmap(&g_bm_a, &refs[path[i]]))
                printf("  (to state %d on %s, step %zu)\n", (int)path[i], v->name, i);
        }
    }

    /* no key or no symbol: no request is made at all and the box says "No data" */
    for (int k = 0; k < 4; k++)
    {
        const char *symbol = (k == 1 || k == 3) ? "" : "XAU";
        const char *key = (k == 0 || k == 3) ? NULL : (k == 2 ? "" : "KEY123");
        fresh_draw(300, 140, k == 1 ? NULL : symbol, key);
        http_script(ESP_OK, 200, "{\"data\":[]}");
        const int calls = g_http.calls;
        log_reset();
        CHECK(widget_stock_chart_update_data() == (k == 1 ? ESP_FAIL : ESP_OK));
        CHECK_INT(g_http.calls, calls);
        CHECK(log_count("not configured") <= 2);                /* the source says it, then the widget */
        CHECK(strstr(g_log, "KEY123") == NULL);
    }

    /* the key and the prices are never in the log, the URL carries the key and is never logged */
    log_reset();
    fresh_draw(300, 140, "XAU", "SECRETKEY99");
    http_script(ESP_OK, 401, "{\"Error Message\":\"bad key SECRETKEY99\"}");
    widget_stock_chart_update_data();
    CHECK(strstr(g_log, "SECRETKEY99") == NULL);
    CHECK(strstr(g_log, "apikey") == NULL);
    CHECK(strstr(g_log, "alphavantage") == NULL);
    CHECK(strstr(g_http.last_url, "SECRETKEY99") != NULL);   /* it was sent, only not logged */
    log_reset();
    fresh(300, 140, "XAU", design_series_s, 50);
    CHECK(strstr(g_log, "4235") == NULL && strstr(g_log, "4223") == NULL && strstr(g_log, "KEY123") == NULL);
}

static void test_transitions(void)
{
    /* resize across the classes with the data kept: the layout is redone alone (no request), the picture is the one of a fresh draw */
    static const int path[][2] = { { 300, 140 }, { 400, 200 }, { 300, 140 }, { 340, 180 }, { 399, 200 }, { 400, 199 }, { 400, 200 }, { 780, 464 }, { 300, 140 } };
    static bitmap_t refs[9];

    for (size_t i = 0; i < sizeof path / sizeof path[0]; i++)
    {
        fresh(path[i][0], path[i][1], "XAU", design_series_s, 50);
        snapshot(&refs[i], path[i][0], path[i][1]);
    }
    fresh(path[0][0], path[0][1], "XAU", design_series_s, 50);
    for (size_t i = 1; i < sizeof path / sizeof path[0]; i++)
    {
        const int calls = g_http.calls;

        g_widget.width = (uint16_t)path[i][0];
        g_widget.height = (uint16_t)path[i][1];
        CHECK(widget_stock_chart_update() == ESP_OK);
        settle();
        CHECK_INT(g_http.calls, calls);
        snapshot(&g_bm_a, path[i][0], path[i][1]);
        CHECK(same_bitmap(&g_bm_a, &refs[i]));
        if (!same_bitmap(&g_bm_a, &refs[i]))
            printf("  (resize to %dx%d, step %zu)\n", path[i][0], path[i][1], i);
    }

    /* the symbol setting changes (a PUT, then update): the old numbers are not the numbers of the new symbol */
    {
        static bitmap_t nodata;

        fresh_draw(300, 140, "XAU", "KEY123");
        snapshot(&nodata, 300, 140);
        CHECK(fresh(300, 140, "XAU", design_series_s, 50) == ESP_OK);
        set_config_value("symbol", "XAG");
        CHECK(widget_stock_chart_update() == ESP_OK);
        settle();
        CHECK_STR(lv_label_get_text(child()->symbol_label), "XAG");
        CHECK(is_hidden(child()->chart));
        CHECK_STR(lv_label_get_text(child()->price_label), STOCK_CHART_NODATA_PRICE);
        CHECK_STR(lv_label_get_text(child()->diff_label), "No data");
        /* its own data arrive */
        http_series(design_series_s_down, 50);
        CHECK(widget_stock_chart_update_data() == ESP_OK);
        CHECK_STR(lv_label_get_text(child()->symbol_label), "XAG");
        CHECK_STR(lv_label_get_text(child()->price_label), "4211.80");
        /* back to the first symbol: no data again until they come */
        set_config_value("symbol", "XAU");
        CHECK(widget_stock_chart_update() == ESP_OK);
        CHECK(is_hidden(child()->chart));
        /* a failed update for the new symbol keeps showing "No data", not the other symbol's curve */
        fail_http("new symbol", ESP_FAIL, 0, NULL);
        CHECK(is_hidden(child()->chart));
        snapshot(&g_bm_a, 300, 140);
        /* the symbol with the spaces around it is the same symbol */
        set_config_value("symbol", "  XAU ");
        http_series(design_series_s, 50);
        CHECK(widget_stock_chart_update_data() == ESP_OK);
        CHECK_STR(lv_label_get_text(child()->symbol_label), "XAU");
        set_config_value("symbol", "XAU");
        CHECK(widget_stock_chart_update() == ESP_OK);
        CHECK(!is_hidden(child()->chart));          /* same symbol: the data stay */
    }

    /* DEFECT 2: prices with decimals draw a real curve, and the curve does not depend on the size of the prices */
    {
        static bitmap_t unit, big, tiny, huge;
        double a[50], b[50], c[50], d[50];

        for (int i = 0; i < 50; i++)
        {
            const double shape = 1.0 + 0.04 * sin(i * 0.37) + 0.0004 * i;          /* 1.0 .. about 1.09 */
            a[i] = shape;                       /* 1.00 .. 1.09: the old (int32_t) cast gave a flat line */
            b[i] = shape * 1000.0;
            c[i] = shape * 0.11;                /* 0.11: two decimals only */
            d[i] = shape * 100000.0;
        }
        fresh_fmt(400, 200, "EURUSD", a, 50, "%.9f");           /* a currency pair is quoted with 4 to 6 decimals */
        snapshot(&unit, 400, 200);
        stock_chart_layout_t l;
        stock_chart_layout(400, 200, &l);
        int rows = 0;
        for (int y = l.chart_y; y < l.base_y; y++)
            if (black_count(&unit, l.chart_x, y, l.chart_x + l.chart_w, y + 1) > 0)
                rows++;
        CHECK(rows > 40);                       /* the curve uses the height of the chart */
        printf("  decimals: a curve of 1.00 .. 1.09 uses %d of the %d rows of the chart\n", rows, l.curve_h);
        fresh_fmt(400, 200, "EURUSD", b, 50, "%.6f");
        snapshot(&big, 400, 200);
        fresh_fmt(400, 200, "EURUSD", c, 50, "%.12f");
        snapshot(&tiny, 400, 200);
        fresh_fmt(400, 200, "EURUSD", d, 50, "%.4f");
        snapshot(&huge, 400, 200);
        /* the texts differ, the chart box is the same pixels (the model is scale-free; prices have two decimals, so 1.0xx and 0.11 round
         * to cents: compare the one with exact cents) */
        int diff_big = 0, diff_tiny = 0, diff_huge = 0;
        for (int y = l.chart_y; y < l.chart_y + l.chart_h; y++)
            for (int x = l.chart_x; x < l.chart_x + l.chart_w; x++)
            {
                diff_big += unit.px[y * 400 + x] != big.px[y * 400 + x];
                diff_tiny += unit.px[y * 400 + x] != tiny.px[y * 400 + x];
                diff_huge += unit.px[y * 400 + x] != huge.px[y * 400 + x];
            }
        printf("  scale: the same curve at 1.0, 1000, 0.11 and 100000: %d, %d, %d chart pixels differ from the first\n", diff_big, diff_tiny, diff_huge);
        CHECK_INT(diff_big, 0);
        CHECK_INT(diff_tiny, 0);
        CHECK_INT(diff_huge, 0);
    }

    /* fewer than 50 points: the curve spreads over the whole width, no empty points; 2 points: one straight segment */
    {
        stock_chart_layout_t l;
        stock_chart_layout(300, 140, &l);
        for (int n = 2; n <= 49; n += (n < 8 ? 1 : 9))
        {
            double p[50];
            for (int i = 0; i < n; i++)
                p[i] = 4200.0 + 10.0 * sin(i * 0.9) + i;
            CHECK(fresh(300, 140, "XAU", p, n) == ESP_OK);
            snapshot(&g_bm_a, 300, 140);
            int first = -1, last = -1;
            for (int x = l.chart_x; x < l.chart_x + l.chart_w; x++)
                if (black_count(&g_bm_a, x, l.chart_y, x + 1, l.base_y) > 0)
                {
                    if (first < 0)
                        first = x;
                    last = x;
                }
            CHECK_INT(first, l.chart_x);
            CHECK_INT(last, l.chart_x + l.chart_w - 1);
            CHECK_INT(child()->data.count, n);
        }
    }

    /* more than 50 points in the answer: the 50 newest are drawn (the older ones change nothing) */
    {
        double many[400];
        static bitmap_t a, b;

        for (int i = 0; i < 400; i++)
            many[i] = 4000.0 + 40.0 * sin(i * 0.21) + (i > 349 ? i - 349 : 0);
        fresh(300, 140, "XAU", many, 400);
        snapshot(&a, 300, 140);
        fresh(300, 140, "XAU", many + 350, 50);
        snapshot(&b, 300, 140);
        CHECK(same_bitmap(&a, &b));
        CHECK_INT(child()->data.count, 50);
    }

    /* a long symbol is cut with "..." and "1D" never reaches the variation; a symbol of non-ASCII bytes is shown as '?' */
    {
        const char *symbols[] = { "BTCUSD", "BTCUSDT-PERPETUAL-LONGNAME", "AAPL", "A", "WWWWWWWWWWWWWWWWWWWW", "\xC3\x89\xE2\x82\xAC" "X", "a\tb\nc", "  ", "" };
        for (int vi = 0; vi < 2; vi++)
            for (size_t i = 0; i < sizeof symbols / sizeof symbols[0]; i++)
            {
                const variant_t *v = &variants[vi];
                stock_chart_layout_t l;
                stock_chart_layout(v->w, v->h, &l);
                fresh_draw(v->w, v->h, symbols[i], "KEY123");
                http_series(design_series(vi, ST_DATA), 50);
                const esp_err_t r = widget_stock_chart_update_data();
                settle();
                stock_chart_t *c = child();
                const char *shown = lv_label_get_text(c->symbol_label);

                CHECK(r == ESP_OK);                 /* an empty symbol asks nothing and says "No data", still ESP_OK */
                for (const char *p = shown; *p; p++)
                    CHECK((unsigned char)*p >= 0x20 && (unsigned char)*p < 0x7F);
                CHECK(lv_obj_get_x(c->timeframe_label) + lv_obj_get_width(c->timeframe_label) + l.header_gap <= lv_obj_get_x(c->diff_label) + 4);
                CHECK(lv_obj_get_x(c->symbol_label) + lv_obj_get_width(c->symbol_label) <= lv_obj_get_x(c->timeframe_label));
                if (strcmp(symbols[i], "BTCUSDT-PERPETUAL-LONGNAME") == 0 || strcmp(symbols[i], "WWWWWWWWWWWWWWWWWWWW") == 0)
                {
                    CHECK_INT(lv_obj_get_height(c->symbol_label), lv_font_get_line_height(lv_obj_get_style_text_font(c->symbol_label, SEL)));
                    snapshot(&g_bm_a, v->w, v->h);
                    /* the header row stays one line: no ink between the header and the price rows of the symbol's column */
                    CHECK_INT(black_count(&g_bm_a, 0, l.symbol_y + lv_obj_get_height(c->symbol_label), 1, l.price_y), 0);
                }
                if (strcmp(symbols[i], "BTCUSD") == 0)
                    CHECK_INT(lv_obj_get_width(c->symbol_label), lv_text_get_width("BTCUSD", 6, lv_obj_get_style_text_font(c->symbol_label, SEL), 0));
            }
    }
    set_config("XAU", "KEY123");
}

/* ------------------------------------------------------------------ the other cases */

static void test_lifecycle(void)
{
    if (g_widget.lv_obj != NULL)
        erase_box();
    CHECK(g_widget.lv_obj == NULL && g_widget.child == NULL);
    set_config("XAU", "KEY123");

    /* before any draw: the data update and the layout update have nothing to work on, and say so, and ask nothing of the network */
    const int calls = g_http.calls;
    CHECK(widget_stock_chart_update_data() == ESP_FAIL);
    CHECK(widget_stock_chart_update() == ESP_FAIL);
    CHECK(widget_stock_chart_erase() == ESP_OK);            /* nothing to erase is not an error */
    CHECK_INT(g_http.calls, calls);

    /* draw, erase: both pointers go (the next data update must not touch freed objects), and twice is harmless */
    fresh(300, 140, "XAU", design_series_s, 50);
    CHECK(g_widget.lv_obj != NULL && g_widget.child != NULL);
    CHECK(widget_stock_chart_erase() == ESP_OK);
    CHECK(g_widget.lv_obj == NULL && g_widget.child == NULL);
    CHECK(!widget_is_drawn(&g_widget));
    CHECK(widget_stock_chart_update_data() == ESP_FAIL);
    CHECK(widget_stock_chart_update() == ESP_FAIL);
    CHECK(widget_stock_chart_erase() == ESP_OK);
    settle();

    /* a draw after an erase starts from "No data" again: the numbers of the erased widget are not shown */
    fresh(300, 140, "XAU", design_series_s, 50);
    erase_box();
    fresh_draw(300, 140, "XAU", "KEY123");
    CHECK(is_hidden(child()->chart));
    CHECK_STR(lv_label_get_text(child()->diff_label), "No data");
    CHECK(!child()->has_data);

    /* the first draw: the objects are made with empty texts and filled at once; "Text" (the default of a fresh label) is never left */
    CHECK_STR(lv_label_get_text(child()->symbol_label), "XAU");
    CHECK_STR(lv_label_get_text(child()->timeframe_label), "1D");
    CHECK_STR(lv_label_get_text(child()->price_label), STOCK_CHART_NODATA_PRICE);
    CHECK(strcmp(lv_label_get_text(child()->arrow_label), "Text") != 0);
    erase_box();

    /* a box with no frame (480 x 320 and more): no frame pixels */
    fresh(480, 320, "XAU", design_series_m, 50);
    snapshot(&g_bm_a, 480, 320);
    CHECK_INT(black_count(&g_bm_a, 476, 0, 480, 320), 0);
    CHECK_INT(black_count(&g_bm_a, 0, 316, 480, 320), 0);
    write_pbm("m_big", &g_bm_a);
    erase_box();

    erase_box();
}

/* The fonts the layout is made for are the ones of the firmware, and have every glyph the widget can ask for: the fonts of the project
 * are their own fallback, so a missing glyph hangs the LVGL task instead of drawing a square. The copies below have no fallback, so
 * that a missing glyph is an answer of `false`, not a hang. */
static bool font_has(const lv_font_t *font, uint32_t cp)
{
    lv_font_t copy = *font;
    lv_font_glyph_dsc_t d;

    copy.fallback = NULL;
    memset(&d, 0, sizeof d);
    return lv_font_get_glyph_dsc(&copy, &d, cp, 0) && d.adv_w > 0;
}

static uint32_t utf8_first(const char *s)
{
    uint32_t cp = 0;
    const unsigned char *p = (const unsigned char *)s;

    if (p[0] < 0x80)
        return p[0];
    if ((p[0] & 0xE0) == 0xC0)
        return ((uint32_t)(p[0] & 0x1F) << 6) | (p[1] & 0x3F);
    if ((p[0] & 0xF0) == 0xE0)
        return ((uint32_t)(p[0] & 0x0F) << 12) | ((uint32_t)(p[1] & 0x3F) << 6) | (p[2] & 0x3F);
    cp = ((uint32_t)(p[0] & 0x07) << 18) | ((uint32_t)(p[1] & 0x3F) << 12) | ((uint32_t)(p[2] & 0x3F) << 6) | (p[3] & 0x3F);
    return cp;
}

static void test_fonts(void)
{
    CHECK_INT(lv_font_get_line_height(&roboto_bold_22), 26);
    CHECK_INT(lv_font_get_line_height(&roboto_bold_28), 32);
    CHECK_INT(lv_font_get_line_height(&roboto_bold_32), 37);
    CHECK_INT(lv_font_get_line_height(&roboto_bold_48), 57);
    CHECK_INT(lv_font_get_line_height(&roboto_reg_16), 20);
    CHECK_INT(lv_font_get_line_height(&roboto_reg_18), 22);
    CHECK_INT(lv_font_get_line_height(&symbol_nerdfont_24), 25);
    CHECK_INT(lv_font_get_line_height(&symbol_nerdfont_32), 33);

    /* the symbol: every printable ASCII code point (the model lets them all through) in the two Bold fonts of the symbol */
    const lv_font_t *sym[2] = { &roboto_bold_22, &roboto_bold_28 };
    for (int f = 0; f < 2; f++)
        for (uint32_t cp = 0x20; cp < 0x7F; cp++)
        {
            const bool has = font_has(sym[f], cp);

            CHECK(has);
            if (!has)
                printf("  (U+%04X missing in the symbol font %d)\n", (unsigned)cp, f);
        }

    /* the price (digits, sign, point, the dash of "no data") and the texts of the header, in the fonts that draw them */
    const lv_font_t *price[2] = { &roboto_bold_32, &roboto_bold_48 };
    for (int f = 0; f < 2; f++)
    {
        for (const char *s = "0123456789.-+"; *s; s++)
            CHECK(font_has(price[f], (uint32_t)*s));
        CHECK(font_has(price[f], utf8_first(STOCK_CHART_NODATA_PRICE)));
        CHECK_INT(utf8_first(STOCK_CHART_NODATA_PRICE), 0x2013);
    }
    const lv_font_t *small[2] = { &roboto_reg_16, &roboto_reg_18 };
    for (int f = 0; f < 2; f++)
        for (const char *s = "0123456789.+-() %No data1D"; *s; s++)
            CHECK(font_has(small[f], (uint32_t)*s));

    /* the two triangles of the arrow, in both icon fonts, and nothing else of the widget uses an icon font */
    const lv_font_t *icons[2] = { &symbol_nerdfont_24, &symbol_nerdfont_32 };
    const uint32_t up = utf8_first(ICON_SYSTEM_TRIANGLE_UP), down = utf8_first(ICON_SYSTEM_TRIANGLE_DOWN);
    CHECK_INT(up, 0xF1A0A);
    CHECK_INT(down, 0xF1A09);
    for (int f = 0; f < 2; f++)
    {
        CHECK(font_has(icons[f], up));
        CHECK(font_has(icons[f], down));
        CHECK(!font_has(icons[f], 'T'));            /* the "Text" of a fresh label would hang: the widget sets the text first */
        CHECK(!font_has(icons[f], '-'));            /* the "-" of the old widget in the icon font: the defect 6 */
    }
    lv_font_glyph_dsc_t d24, d32;
    memset(&d24, 0, sizeof d24);
    memset(&d32, 0, sizeof d32);
    lv_font_get_glyph_dsc(&symbol_nerdfont_24, &d24, up, 0);
    lv_font_get_glyph_dsc(&symbol_nerdfont_32, &d32, up, 0);
    CHECK(d24.box_w < d32.box_w);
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
        const int vi = i % 2;

        fresh(variants[vi].w, variants[vi].h, i % 3 ? "XAU" : "BTCUSDT", design_series(vi, (state_t)(i % 3)), 50);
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
    CHECK(worst < 6144);                            /* 7 objects, 5 texts, 50 points: the chart is the biggest (the 96 KB pool of the board) */

    /* a long run of updates that change the series (the same objects, no growth) */
    fresh(400, 200, "XAU", design_series_m, 50);
    lv_mem_monitor(&m1);
    const size_t before = m1.total_size - m1.free_size;
    for (int i = 0; i < 300; i++)
    {
        double p[50];

        for (int k = 0; k < 50; k++)
            p[k] = 4000.0 + 30.0 * sin(k * 0.3 + i) + k;
        http_series(p, 50);
        CHECK(widget_stock_chart_update_data() == ESP_OK);
        if (i % 25 == 0)
            settle();
    }
    settle();
    lv_mem_monitor(&m2);
    CHECK((m2.total_size - m2.free_size) <= before + 64);
    erase_box();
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
    for (int vi = 0; vi < 2; vi++)
        for (int st = 0; st < ST_COUNT; st++)
            check_state(vi, (state_t)st);
    printf("  objects and pixels of the 8 states: %d checks so far\n", g_checks);
    test_failures();
    printf("  failed updates: %d checks so far\n", g_checks);
    test_transitions();
    printf("  transitions: %d checks so far\n", g_checks);
    test_lifecycle();
    test_memory();

    printf("stock_chart render: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
