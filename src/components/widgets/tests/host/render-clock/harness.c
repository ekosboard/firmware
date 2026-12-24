/* Host test and render of the real widget/clock.c on the real LVGL 9.2.2 (the managed component of the tree), with the real fonts,
 * clock_model.c, widget_frame.c and time_format.c, on the display of the board (800 x 480, I1, direct render, no antialiasing).
 *
 * What it checks:
 *   - the objects, for each class (S 200x120, M 280x160, L 360x240) and each state (date shown or hidden, 24 h, 12 h, no time): which
 *     labels and whether the rule are visible, their position, size, font and text, against tables copied from the design of this change
 *     (not computed from the model);
 *   - the pixels: the ink of each element alone (the header above the rule, the digits under it and never touching it, AM/PM on the
 *     baseline of its line), nothing in the 8 px at the right and at the bottom but the 4 px frame, the time alone centred in height and
 *     in width;
 *   - the widest cases: every minute of the day in the two formats, every day of three years in each class, no text out of the box or
 *     closer than 6 px to another one;
 *   - the transitions of a living widget (date shown and hidden, 24 h and 12 h, time and no time, paper and block, a resize across the
 *     classes), each ending on the very same pixels as a fresh draw of the same state;
 *   - the life cycle (update and erase before the draw, erase twice) and the memory of LVGL.
 * With an out-dir every state of the list of images writes <name>.pbm (the box of the widget, P4, 1 = black, the frame included).
 *
 * Usage: harness [out-dir]. Exit status 0 = every check passed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "lvgl.h"
#include "font.h"
#include "widget.h"
#include "widget/clock.h"
#include "widget_frame.h"
#include "clock_model.h"
#include "time_format.h"

#define W 800
#define H 480
#define BOX_X 8
#define BOX_Y 8

static int g_checks, g_failed;
static const char *g_case = "";
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d [%s]: %s\n", __FILE__, __LINE__, g_case, #cond); } } while (0)
#define CHECK_STR(a, b) do { const char *x_ = (a), *y_ = (b); g_checks++; if (strcmp(x_, y_) != 0) { g_failed++; \
    printf("FAIL %s:%d [%s]: %s is \"%s\", wanted \"%s\"\n", __FILE__, __LINE__, g_case, #a, x_, y_); } } while (0)
#define CHECK_INT(a, b) do { long x_ = (long)(a), y_ = (long)(b); g_checks++; if (x_ != y_) { g_failed++; \
    printf("FAIL %s:%d [%s]: %s is %ld, wanted %ld\n", __FILE__, __LINE__, g_case, #a, x_, y_); } } while (0)

static const char *g_out;
static int g_worst_off;                     /* the ink of a centred line off the middle: left margin minus right margin */

/* ------------------------------------------------------------------ the platform */

static widget_t g_widget = { .type = WIDGET_TYPE_CLOCK, .pos_x = BOX_X, .pos_y = BOX_Y, .width = 280, .height = 160 };
static const char *g_style = "paper";
static const char *g_show_date;             /* NULL: the setting is absent (an old widget), "true", "false" */
static bool g_synced = true;
static time_t g_shown;

esp_err_t get_widget_by_type(const widget_type_t type, widget_t **w)
{
    if (type != WIDGET_TYPE_CLOCK)
        return ESP_FAIL;
    *w = &g_widget;
    return ESP_OK;
}

const char *widget_config_list_get_value(widget_config_t *head, const char *key)
{
    (void)head;
    if (strcmp(key, "style") == 0)
        return g_style;
    if (strcmp(key, "show_date") == 0)
        return g_show_date;
    return NULL;
}

bool widget_schedule_time_is_synced(void) { return g_synced; }
time_t widget_schedule_display_time(void) { return g_shown; }

static time_t at(int year, int month, int day, int hour, int min)
{
    struct tm tm;
    memset(&tm, 0, sizeof tm);
    tm.tm_year = year - 1900;
    tm.tm_mon = month - 1;
    tm.tm_mday = day;
    tm.tm_hour = hour;
    tm.tm_min = min;
    return timegm(&tm);
}

/* The sample of the design: Thursday 3 December 2026, 14:32 ("2:32 PM"). */
#define SAMPLE  at(2026, 12, 3, 14, 32)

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
    for (int i = 0; i < 3; i++)
        lv_refr_now(NULL);
}

typedef struct { int w, h; unsigned char px[480 * 320]; } bitmap_t;
static bitmap_t g_bm_a, g_bm_b;

static void snapshot(bitmap_t *b)
{
    b->w = g_widget.width;
    b->h = g_widget.height;
    if ((size_t)b->w * (size_t)b->h > sizeof b->px)
    {
        printf("FAIL: a %dx%d box is bigger than the snapshot\n", b->w, b->h);
        exit(2);
    }
    for (int y = 0; y < b->h; y++)
        for (int x = 0; x < b->w; x++)
            b->px[y * b->w + x] = (unsigned char)pixel_black(BOX_X + x, BOX_Y + y);
}

static bool same_bitmap(const bitmap_t *a, const bitmap_t *b)
{
    return a->w == b->w && a->h == b->h && memcmp(a->px, b->px, (size_t)a->w * (size_t)a->h) == 0;
}

static void write_pbm(const char *name)
{
    if (g_out == NULL)
        return;
    snapshot(&g_bm_a);
    char path[512];
    snprintf(path, sizeof path, "%s/%s.pbm", g_out, name);
    FILE *f = fopen(path, "wb");
    if (!f)
    {
        perror(path);
        exit(2);
    }
    fprintf(f, "P4\n%d %d\n", g_bm_a.w, g_bm_a.h);
    for (int y = 0; y < g_bm_a.h; y++)
        for (int bx = 0; bx < (g_bm_a.w + 7) / 8; bx++)
        {
            int v = 0;
            for (int i = 0; i < 8; i++)
                v = (v << 1) | ((bx * 8 + i < g_bm_a.w) ? g_bm_a.px[y * g_bm_a.w + bx * 8 + i] : 0);
            fputc(v, f);
        }
    fclose(f);
}

/* ------------------------------------------------------------------ driving the widget */

typedef struct {
    int             w, h;
    const char      *show_date;     /* NULL, "true" or "false" */
    time_format_t   fmt;
    bool            synced;
    time_t          now;
    const char      *style;
} state_t;

static void set_inputs(const state_t *s)
{
    g_widget.width = (uint16_t)s->w;
    g_widget.height = (uint16_t)s->h;
    g_show_date = s->show_date;
    g_style = s->style ? s->style : "paper";
    g_synced = s->synced;
    g_shown = s->now;
    time_format_set_current(s->fmt);
}

static void erase_box(void)
{
    CHECK(widget_clock_erase() == ESP_OK);
    settle();
}

/* A draw of a new widget in this state, as the screen manager does it. */
static void fresh(const state_t *s)
{
    if (g_widget.lv_obj != NULL)
        erase_box();
    set_inputs(s);
    CHECK(widget_clock_draw(g_screen) == ESP_OK);
    settle();
    lv_obj_update_layout(g_widget.lv_obj);
}

/* The same widget, living: a setting or the size changed (widget_clock_update), then the data update of the minute. */
static void living(const state_t *s)
{
    set_inputs(s);
    CHECK(widget_clock_update() == ESP_OK);
    esp_err_t err = widget_clock_update_data();
    CHECK(err == (s->synced ? ESP_OK : ESP_ERR_INVALID_STATE));
    settle();
    lv_obj_update_layout(g_widget.lv_obj);
}

/* The children of the box, in the order clock_build() made them. */
enum { EL_RULE, EL_TIME, EL_WEEKDAY, EL_DATE, EL_AMPM, EL_COUNT };

static lv_obj_t *element(int i)
{
    return lv_obj_get_child(g_widget.lv_obj, i);
}

static bool visible(int i)
{
    return !lv_obj_has_flag(element(i), LV_OBJ_FLAG_HIDDEN);
}

/* The box of an element relative to the widget. */
static lv_area_t area_of(int i)
{
    lv_area_t a;
    lv_obj_get_coords(element(i), &a);
    a.x1 -= BOX_X;
    a.x2 -= BOX_X;
    a.y1 -= BOX_Y;
    a.y2 -= BOX_Y;
    return a;
}

typedef struct { bool any; int x0, x1, y0, y1; } ink_t;

/* The bounding box of what one element alone draws: every other child is hidden for the render, then given back. In a block box the
 * ink is what is white. */
static ink_t ink_of(int el, bool block)
{
    bool was[EL_COUNT];
    for (int i = 0; i < EL_COUNT; i++)
    {
        was[i] = visible(i);
        if (i != el)
            lv_obj_add_flag(element(i), LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_invalidate(g_screen);
    settle();
    snapshot(&g_bm_b);
    for (int i = 0; i < EL_COUNT; i++)
        if (was[i])
            lv_obj_remove_flag(element(i), LV_OBJ_FLAG_HIDDEN);
    lv_obj_invalidate(g_screen);
    settle();

    /* the frame is not ink */
    const int frame = widget_frame_wanted(g_widget.width, g_widget.height) ? WIDGET_FRAME_WIDTH : 0;
    ink_t k = { 0 };
    for (int y = 0; y < g_bm_b.h - frame; y++)
        for (int x = 0; x < g_bm_b.w - frame; x++)
            if (g_bm_b.px[y * g_bm_b.w + x] == (block ? 0 : 1))
            {
                if (!k.any || x < k.x0) k.x0 = x;
                if (!k.any || x > k.x1) k.x1 = x;
                if (!k.any || y < k.y0) k.y0 = y;
                if (!k.any || y > k.y1) k.y1 = y;
                k.any = true;
            }
    return k;
}

/* Nothing but the frame in the last 8 px on the right and at the bottom (in a big box, which has no frame, nothing at all). */
static void check_margins(bool block)
{
    snapshot(&g_bm_a);
    const int w = g_bm_a.w, h = g_bm_a.h;
    const bool framed = widget_frame_wanted(w, h);
    const int frame = framed ? WIDGET_FRAME_WIDTH : 0;
    const int ground = block ? 1 : 0;
    int bad_right = 0, bad_bottom = 0, bad_frame = 0;

    for (int y = 0; y < h - frame; y++)
        for (int x = w - 8; x < w - frame; x++)
            bad_right += g_bm_a.px[y * w + x] != ground;
    for (int y = h - 8; y < h - frame; y++)
        for (int x = 0; x < w - frame; x++)
            bad_bottom += g_bm_a.px[y * w + x] != ground;
    if (framed)     /* black in both styles */
    {
        for (int y = 0; y < h; y++)
            for (int x = w - frame; x < w; x++)
                bad_frame += g_bm_a.px[y * w + x] != 1;
        for (int y = h - frame; y < h; y++)
            for (int x = 0; x < w; x++)
                bad_frame += g_bm_a.px[y * w + x] != 1;
    }
    CHECK_INT(bad_right, 0);
    CHECK_INT(bad_bottom, 0);
    CHECK_INT(bad_frame, 0);
}

/* ------------------------------------------------------------------ the states of the design */

typedef struct {
    bool            show;
    const char      *text;
    const lv_font_t *font;
    int             x, y;       /* x: the left edge, or the distance from the right edge when right; not used when mid */
    bool            right;
    bool            mid;        /* centred in the width the frame leaves */
} label_spec_t;

typedef struct {
    const char      *name;
    int             w, h;
    const char      *show_date;
    time_format_t   fmt;
    bool            synced;
    label_spec_t    time, weekday, date, ampm;
    bool            rule;
    int             rule_y;
} spec_t;

#define ON(t, f, x, y)      { true, t, &f, x, y, false, false }
#define RIGHT(t, f, x, y)   { true, t, &f, x, y, true, false }
#define MID(t, f, y)        { true, t, &f, 0, y, false, true }
#define OFF                 { false, NULL, NULL, 0, 0, false, false }

/* Class M in 12 h: the date leaves the right edge to "PM" (28 px in roboto_bold_18) and 8 px: 15 + 28 + 8. */
#define M_DATE_12H_X        51

static const spec_t SPECS[] = {
    /* ---- the date in the header ---- */
    { "S_date_24h", 200, 120, "true", TIME_FORMAT_24H, true,
        ON("14:32", roboto_bold_64, 13, 43), OFF, ON("Thu 3 Dec", roboto_bold_22, 15, 12), OFF, true, 44 },
    { "S_date_12h", 200, 120, "true", TIME_FORMAT_12H, true,
        ON("2:32", roboto_bold_64, 13, 43), OFF, ON("Thu 3 Dec", roboto_bold_22, 15, 12), RIGHT("PM", roboto_bold_22, 15, 12), true, 44 },
    { "S_date_nodata", 200, 120, "true", TIME_FORMAT_24H, false,
        ON("--:--", roboto_bold_64, 13, 43), OFF, ON("Time not synced", roboto_reg_22, 15, 12), OFF, true, 44 },
    { "M_date_24h", 280, 160, "true", TIME_FORMAT_24H, true,
        ON("14:32", roboto_bold_96, 12, 46), ON("Thursday", roboto_bold_24, 15, 12), RIGHT("3 Dec", roboto_reg_24, 15, 12), OFF, true, 48 },
    { "M_date_12h", 280, 160, "true", TIME_FORMAT_12H, true,
        ON("2:32", roboto_bold_96, 12, 46), ON("Thursday", roboto_bold_24, 15, 12), RIGHT("3 Dec", roboto_reg_24, M_DATE_12H_X, 12),
        RIGHT("PM", roboto_bold_18, 15, 17), true, 48 },
    { "M_date_nodata", 280, 160, "true", TIME_FORMAT_24H, false,
        ON("--:--", roboto_bold_96, 12, 46), OFF, ON("Time not synced", roboto_reg_24, 16, 12), OFF, true, 48 },
    { "L_date_24h", 360, 240, "true", TIME_FORMAT_24H, true,
        ON("14:32", roboto_bold_128, 10, 94), ON("Thursday", roboto_bold_48, 16, 4), ON("3 December 2026", roboto_reg_24, 15, 65), OFF, true, 100 },
    { "L_date_12h", 360, 240, "true", TIME_FORMAT_12H, true,
        ON("2:32", roboto_bold_128, 10, 94), ON("Thursday", roboto_bold_48, 16, 4), ON("3 December 2026", roboto_reg_24, 15, 65),
        RIGHT("PM", roboto_bold_32, 16, 20), true, 100 },
    { "L_date_nodata", 360, 240, "true", TIME_FORMAT_24H, false,
        ON("--:--", roboto_bold_128, 10, 94), OFF, ON("Time not synced", roboto_reg_28, 16, 62), OFF, true, 100 },
    /* ---- the date hidden ---- */
    { "S_nodate_24h", 200, 120, "false", TIME_FORMAT_24H, true,
        MID("14:32", roboto_bold_64, 20), OFF, OFF, OFF, false, 0 },
    { "S_nodate_12h", 200, 120, "false", TIME_FORMAT_12H, true,
        MID("2:32", roboto_bold_64, 7), OFF, OFF, MID("PM", roboto_bold_22, 74), false, 0 },
    { "S_nodate_nodata", 200, 120, "false", TIME_FORMAT_24H, false,
        MID("--:--", roboto_bold_64, 7), OFF, MID("Time not synced", roboto_reg_22, 74), OFF, false, 0 },
    { "M_nodate_24h", 280, 160, "false", TIME_FORMAT_24H, true,
        MID("14:32", roboto_bold_96, 21), OFF, OFF, OFF, false, 0 },
    { "M_nodate_12h", 280, 160, "false", TIME_FORMAT_12H, true,
        MID("2:32", roboto_bold_96, 6), OFF, OFF, MID("PM", roboto_bold_24, 104), false, 0 },
    { "M_nodate_nodata", 280, 160, "false", TIME_FORMAT_24H, false,
        MID("--:--", roboto_bold_96, 6), OFF, MID("Time not synced", roboto_reg_24, 104), OFF, false, 0 },
    { "L_nodate_24h", 360, 240, "false", TIME_FORMAT_24H, true,
        MID("14:32", roboto_bold_128, 43), OFF, OFF, OFF, false, 0 },
    { "L_nodate_12h", 360, 240, "false", TIME_FORMAT_12H, true,
        MID("2:32", roboto_bold_128, 25), OFF, OFF, MID("PM", roboto_bold_32, 153), false, 0 },
    { "L_nodate_nodata", 360, 240, "false", TIME_FORMAT_24H, false,
        MID("--:--", roboto_bold_128, 26), OFF, MID("Time not synced", roboto_reg_28, 156), OFF, false, 0 },
};

static state_t state_of(const spec_t *p, const char *style)
{
    return (state_t){ .w = p->w, .h = p->h, .show_date = p->show_date, .fmt = p->fmt, .synced = p->synced, .now = SAMPLE, .style = style };
}

/* The width the frame leaves to the content. */
static int inner_width(int w, int h)
{
    return w - (widget_frame_wanted(w, h) ? WIDGET_FRAME_WIDTH : 0);
}

/* The label of a text centred in width: as much room on its left as on its right, to the pixel. */
static void check_mid_label(int el)
{
    const lv_area_t a = area_of(el);
    const int left = a.x1;
    const int right = inner_width(g_widget.width, g_widget.height) - 1 - a.x2;
    if (abs(left - right) > 1)
        printf("  [%s] element %d: %d px on the left, %d on the right\n", g_case, el, left, right);
    CHECK(abs(left - right) <= 1);
}

static void check_label(int el, const label_spec_t *l, int box_w)
{
    CHECK_INT(visible(el), l->show);
    if (!l->show || !visible(el))
        return;
    CHECK_STR(lv_label_get_text(element(el)), l->text);
    CHECK(lv_obj_get_style_text_font(element(el), LV_PART_MAIN) == l->font);
    const lv_area_t a = area_of(el);
    if (l->mid)
        check_mid_label(el);
    else if (l->right)
        CHECK_INT(box_w - 1 - a.x2, l->x);
    else
        CHECK_INT(a.x1, l->x);
    CHECK_INT(a.y1, l->y);
}

/* The ink of the block of a box without date: the digits, and the line under them when there is one, in height; each one in width. */
static void check_centred(const spec_t *p, bool block)
{
    ink_t top = ink_of(EL_TIME, block);
    ink_t low = top;
    if (p->ampm.show)
        low = ink_of(EL_AMPM, block);
    if (p->date.show)
        low = ink_of(EL_DATE, block);
    CHECK(top.any && low.any);
    const int frame = widget_frame_wanted(p->w, p->h) ? WIDGET_FRAME_WIDTH : 0;
    const int above = top.y0;
    /* "--:--" is dashes and dots around the middle of the digits: the digits of a time give the position, checked in the time states.
     * A descender (the "y" of "synced") is not part of the height that is centred. */
    const int below = p->h - frame - 1 - low.y1;
    if (p->synced)
    {
        if (abs(above - below) > 2)
            printf("  [%s] above %d, below %d\n", g_case, above, below);
        CHECK(abs(above - below) <= 2);
    }
    /* In width the label is centred, not its ink: the digits all take the same advance and a "1" or a ":" does not fill it, so that a
     * centred time does not move from one minute to the next (in 12 h it does when the hour takes or loses a digit). The ink stays near
     * the middle. */
    const int inner = inner_width(p->w, p->h);
    const ink_t *lines[2] = { &top, &low };
    for (int i = 0; i < ((p->ampm.show || p->date.show) ? 2 : 1); i++)
    {
        const int off = lines[i]->x0 - (inner - 1 - lines[i]->x1);
        if (abs(off) > g_worst_off)
            g_worst_off = abs(off);
        if (abs(off) > p->w / 20)
            printf("  [%s] line %d: ink off the middle by %d px\n", g_case, i, off);
        CHECK(abs(off) <= p->w / 20);
    }
}

static void check_state(const spec_t *p, const char *style)
{
    const bool block = strcmp(style, "block") == 0;
    char name[64];
    snprintf(name, sizeof name, "%s_%s", p->name, style);
    g_case = name;

    const state_t s = state_of(p, style);
    fresh(&s);

    /* the box: no padding and no border but the frame */
    CHECK_INT(lv_obj_get_width(g_widget.lv_obj), p->w);
    CHECK_INT(lv_obj_get_height(g_widget.lv_obj), p->h);
    CHECK_INT(lv_obj_get_style_border_width(g_widget.lv_obj, LV_PART_MAIN), widget_frame_wanted(p->w, p->h) ? 4 : 0);

    check_label(EL_TIME, &p->time, p->w);
    check_label(EL_WEEKDAY, &p->weekday, p->w);
    check_label(EL_DATE, &p->date, p->w);
    check_label(EL_AMPM, &p->ampm, p->w);
    CHECK_INT(visible(EL_RULE), p->rule);
    if (p->rule)
    {
        const lv_area_t a = area_of(EL_RULE);
        CHECK_INT(a.x1, 16);
        CHECK_INT(a.y1, p->rule_y);
        CHECK_INT(lv_area_get_width(&a), p->w - 32);
        CHECK_INT(lv_area_get_height(&a), 2);
    }
    check_margins(block);

    /* the ink of each element, alone */
    ink_t ink[EL_COUNT] = { 0 };
    for (int i = 0; i < EL_COUNT; i++)
        if (visible(i))
        {
            ink[i] = ink_of(i, block);
            CHECK(ink[i].any);
        }

    if (p->rule)
    {
        const int above_rule = p->rule_y, under_rule = p->rule_y + 2;
        for (int i = EL_WEEKDAY; i < EL_COUNT; i++)
            if (visible(i))
                CHECK(ink[i].y1 <= above_rule - 4);                /* the header, clear of the rule */
        CHECK(ink[EL_TIME].y0 >= under_rule + 8);                  /* the digits, clear of the rule */
        CHECK(ink[EL_RULE].x0 == 16 && ink[EL_RULE].x1 == p->w - 17);
    }
    else
    {
        check_centred(p, block);
        if (visible(EL_AMPM))
        {
            CHECK(ink[EL_AMPM].y0 >= ink[EL_TIME].y1 + 8);             /* under the digits */
        }
        if (visible(EL_DATE))
            CHECK(ink[EL_DATE].y0 >= ink[EL_TIME].y1 + 6);
    }
    /* AM/PM on the baseline of its line of the header: the text of the line may have descenders, the capitals of "PM" do not */
    if (p->rule && visible(EL_AMPM))
    {
        const int line = visible(EL_WEEKDAY) ? EL_WEEKDAY : EL_DATE;
        const lv_font_t *f_line = lv_obj_get_style_text_font(element(line), LV_PART_MAIN);
        const lv_font_t *f_ampm = lv_obj_get_style_text_font(element(EL_AMPM), LV_PART_MAIN);
        CHECK_INT(area_of(EL_AMPM).y1 + f_ampm->line_height - f_ampm->base_line, area_of(line).y1 + f_line->line_height - f_line->base_line);
    }
    write_pbm(name);
}

/* ------------------------------------------------------------------ the widest cases */

/* Two labels on screen never closer than 6 px when they share rows, and every label inside the box with 8 px clear at the right.
 * The time label is checked apart: its box is as tall as its font. */
static void check_row(void)
{
    const int w = g_widget.width;
    for (int i = EL_WEEKDAY; i < EL_COUNT; i++)
    {
        if (!visible(i))
            continue;
        const lv_area_t a = area_of(i);
        CHECK(a.x1 >= 0 && a.x2 < w - 8);
        for (int j = i + 1; j < EL_COUNT; j++)
        {
            if (!visible(j))
                continue;
            const lv_area_t b = area_of(j);
            if (a.y1 <= b.y2 && b.y1 <= a.y2)
                CHECK(a.x1 - 6 > b.x2 || b.x1 - 6 > a.x2);
        }
    }
    const lv_area_t t = area_of(EL_TIME);
    CHECK(t.x1 >= 0 && t.x2 < w - 8);
}

static const struct { int w, h; } CLASS_BOX[3] = { { 200, 120 }, { 280, 160 }, { 360, 240 } };

static void test_widest(void)
{
    g_case = "widest";
    for (int c = 0; c < 3; c++)
        for (int show = 0; show < 2; show++)
            for (int fmt = 0; fmt < 2; fmt++)
            {
                state_t s = { .w = CLASS_BOX[c].w, .h = CLASS_BOX[c].h, .show_date = show ? "true" : "false",
                              .fmt = fmt ? TIME_FORMAT_12H : TIME_FORMAT_24H, .synced = true, .now = at(2026, 9, 30, 0, 0), .style = "paper" };
                fresh(&s);
                /* every minute of the day, on the widget that stays on screen (only the text changes) */
                int widest = 0;
                int narrow_w = 10000, wide_w = 0;      /* the width of the time label over the day */
                for (int m = 0; m < 1440; m++)
                {
                    g_shown = at(2026, 9, 30, m / 60, m % 60);
                    CHECK(widget_clock_update_data() == ESP_OK);
                    lv_obj_update_layout(g_widget.lv_obj);
                    check_row();
                    if (!show)
                    {
                        check_mid_label(EL_TIME);
                        if (visible(EL_AMPM))
                            check_mid_label(EL_AMPM);
                    }
                    const lv_area_t time = area_of(EL_TIME);
                    const int width = lv_area_get_width(&time);
                    if (width < narrow_w)
                        narrow_w = width;
                    if (width > wide_w)
                        wide_w = width;
                    const int right = time.x2;
                    if (right > widest)
                    {
                        widest = right;
                        settle();
                        check_margins(false);
                    }
                }
                printf("  %dx%d %s %s: the widest time ends at x = %d of %d, the label is %d to %d px wide\n", s.w, s.h, show ? "date" : "no date",
                       fmt ? "12h" : "24h", widest, s.w, narrow_w, wide_w);
                if (!fmt)
                    CHECK_INT(wide_w, narrow_w);        /* 24 h: a centred time never moves */
            }

    /* every day of three years: the date in the header of each class, both formats (AM and PM are not as wide) */
    for (int c = 0; c < 3; c++)
        for (int fmt = 0; fmt < 2; fmt++)
        {
            state_t s = { .w = CLASS_BOX[c].w, .h = CLASS_BOX[c].h, .show_date = "true", .fmt = fmt ? TIME_FORMAT_12H : TIME_FORMAT_24H,
                          .synced = true, .now = at(2026, 1, 1, 9, 5), .style = "paper" };
            fresh(&s);
            for (int d = 0; d < 3 * 365; d++)
            {
                g_shown = at(2026, 1, 1 + d, d % 2 ? 9 : 21, 5);
                CHECK(widget_clock_update_data() == ESP_OK);
                lv_obj_update_layout(g_widget.lv_obj);
                check_row();
            }
        }
    erase_box();
}

/* ------------------------------------------------------------------ a box that is bigger than a class, and the smallest */

static void test_sizes(void)
{
    static const struct { int w, h; } boxes[] = { { 200, 120 }, { 279, 159 }, { 280, 159 }, { 279, 160 }, { 280, 160 }, { 359, 240 },
                                                  { 360, 239 }, { 360, 240 }, { 479, 319 }, { 480, 320 }, { 200, 300 }, { 480, 160 } };
    for (size_t i = 0; i < sizeof boxes / sizeof boxes[0]; i++)
        for (int show = 0; show < 2; show++)
            for (int fmt = 0; fmt < 3; fmt++)       /* 24 h, 12 h, no time */
            {
                char name[64];
                snprintf(name, sizeof name, "%dx%d %s %s", boxes[i].w, boxes[i].h, show ? "date" : "nodate", fmt == 2 ? "nodata" : fmt ? "12h" : "24h");
                g_case = name;
                const state_t s = { .w = boxes[i].w, .h = boxes[i].h, .show_date = show ? "true" : "false",
                                    .fmt = fmt == 1 ? TIME_FORMAT_12H : TIME_FORMAT_24H, .synced = fmt != 2, .now = SAMPLE, .style = "paper" };
                fresh(&s);
                check_margins(false);
                check_row();
                if (!show)
                    for (int e = EL_TIME; e < EL_COUNT; e++)
                        if (visible(e))
                            check_mid_label(e);
                ink_t time = ink_of(EL_TIME, false);
                CHECK(time.any);
                if (!show && s.synced)          /* the time alone follows the box; "AM/PM" and the message follow it */
                {
                    spec_t p = { .w = s.w, .h = s.h, .synced = true };
                    p.ampm.show = fmt == 1;
                    check_centred(&p, false);
                }
                if (show)
                    CHECK(visible(EL_RULE) && lv_obj_get_width(element(EL_RULE)) == s.w - 32);
            }
    erase_box();
}

/* ------------------------------------------------------------------ a living widget */

static void test_transitions(void)
{
    static const state_t walk[] = {
        { 280, 160, "true", TIME_FORMAT_24H, true, 0, "paper" },
        { 280, 160, "false", TIME_FORMAT_24H, true, 0, "paper" },
        { 280, 160, "false", TIME_FORMAT_12H, true, 0, "paper" },
        { 280, 160, "true", TIME_FORMAT_12H, true, 0, "paper" },
        { 280, 160, "true", TIME_FORMAT_12H, false, 0, "paper" },
        { 280, 160, "false", TIME_FORMAT_12H, false, 0, "paper" },
        { 280, 160, "false", TIME_FORMAT_24H, true, 0, "block" },
        { 360, 240, "true", TIME_FORMAT_24H, true, 0, "block" },
        { 200, 120, "true", TIME_FORMAT_12H, true, 0, "block" },
        { 200, 120, "false", TIME_FORMAT_12H, true, 0, "paper" },
        { 480, 320, "true", TIME_FORMAT_24H, true, 0, "paper" },
        { 280, 160, NULL, TIME_FORMAT_24H, true, 0, "paper" },       /* a widget of before the setting: the date */
        { 280, 160, "true", TIME_FORMAT_24H, true, 0, "paper" },
    };
    state_t s = walk[0];
    s.now = SAMPLE;
    fresh(&s);

    for (size_t i = 0; i < sizeof walk / sizeof walk[0]; i++)
    {
        char name[32];
        snprintf(name, sizeof name, "walk step %zu", i);
        g_case = name;
        s = walk[i];
        s.now = SAMPLE + (time_t)i * 3600;
        living(&s);
        snapshot(&g_bm_a);
        const bitmap_t live = g_bm_a;
        fresh(&s);
        snapshot(&g_bm_b);
        CHECK(same_bitmap(&live, &g_bm_b));
    }

    /* absent and "true" are the same picture; anything but "false" shows the date */
    static const char *const shows[] = { NULL, "true", "", "0", "no", "False" };
    g_case = "values of show_date";
    state_t base = { 280, 160, "true", TIME_FORMAT_24H, true, 0, "paper" };
    base.now = SAMPLE;
    fresh(&base);
    snapshot(&g_bm_a);
    const bitmap_t wanted = g_bm_a;
    for (size_t i = 0; i < sizeof shows / sizeof shows[0]; i++)
    {
        state_t t = base;
        t.show_date = shows[i];
        fresh(&t);
        snapshot(&g_bm_b);
        CHECK(same_bitmap(&wanted, &g_bm_b));
    }
    erase_box();
}

/* ------------------------------------------------------------------ life cycle and memory */

static void test_lifecycle(void)
{
    g_case = "life cycle";
    if (g_widget.lv_obj != NULL)
        erase_box();
    CHECK(widget_clock_update() != ESP_OK);             /* never drawn */
    CHECK(widget_clock_update_data() != ESP_OK);
    CHECK(widget_clock_erase() == ESP_OK);
    CHECK(widget_clock_erase() == ESP_OK);
    CHECK(g_widget.lv_obj == NULL && g_widget.child == NULL);
}

static void test_memory(void)
{
    g_case = "memory";
    lv_mem_monitor_t m0, m1, m2;

    settle();
    lv_mem_monitor(&m0);
    const size_t base = m0.total_size - m0.free_size;
    size_t worst = 0;
    for (int i = 0; i < 60; i++)
    {
        const state_t s = { CLASS_BOX[i % 3].w, CLASS_BOX[i % 3].h, i % 2 ? "true" : "false", i % 4 < 2 ? TIME_FORMAT_12H : TIME_FORMAT_24H,
                            i % 5 != 0, SAMPLE, i % 7 < 3 ? "block" : "paper" };
        fresh(&s);
        lv_mem_monitor(&m1);
        const size_t used = m1.total_size - m1.free_size - base;
        if (used > worst)
            worst = used;
        erase_box();
    }
    lv_mem_monitor(&m2);
    const size_t after = m2.total_size - m2.free_size;
    printf("  LVGL memory: at most %zu bytes while the clock is drawn, %zd after 60 draws and erases\n", worst, (ssize_t)(after - base));
    CHECK(after <= base + 64);
    CHECK(worst < 4096);
}

int main(int argc, char **argv)
{
    g_out = argc > 1 ? argv[1] : NULL;
    setvbuf(stdout, NULL, _IONBF, 0);            /* a sanitizer abort must not swallow the FAIL lines before it */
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
    lv_obj_set_style_bg_opa(g_screen, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_remove_flag(g_screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_screen_load(g_screen);

    for (size_t i = 0; i < sizeof SPECS / sizeof SPECS[0]; i++)
    {
        check_state(&SPECS[i], "paper");
        check_state(&SPECS[i], "block");
    }
    printf("  objects and pixels of the %zu states in the two styles: %d checks so far\n", sizeof SPECS / sizeof SPECS[0], g_checks);
    test_widest();
    printf("  widest texts: %d checks so far\n", g_checks);
    test_sizes();
    printf("  other sizes: %d checks so far\n", g_checks);
    test_transitions();
    printf("  transitions: %d checks so far\n", g_checks);
    test_lifecycle();
    test_memory();

    printf("  time alone: the ink of a line is at most %d px off the middle (left margin minus right margin)\n", g_worst_off);
    printf("clock render: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
