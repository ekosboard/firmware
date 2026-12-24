/* Host test and render of the real widget/simple_date.c on the real LVGL 9.2.2 (the managed component of the tree), with the real fonts,
 * simple_date_model.c and widget_frame.c, on the display of the board (800 x 480, I1, direct render, no antialiasing). The clock is a
 * variable of the harness (time() is replaced).
 *
 * What it checks (design SPEC 8.5): for each class (S 170x170, M 250x200) and each state (a date, no data), the objects the widget made:
 * position, size, font, text, colour of the two labels and the rule, and the box (no padding, no border but the 4 px frame on the right
 * and at the bottom). The class rule at the limits (249x200, 250x199, 170x170, 400x300 ...). The widest texts: the 7 names of the days and
 * the days 01 to 31 in both classes against the room the SPEC gives. The transitions of a living widget (a date, no data, a date;
 * a resize across the classes; a new day; a clock that gets set), each ending on the very same pixels as a fresh draw of the same state.
 * The life cycle (update and erase before the draw, erase twice, a draw between two data updates), the update window of the template
 * is not the widget's business (checked by the template test), and the memory of LVGL.
 * With an out-dir, every state writes <name>.pbm (the box of the widget, P4, 1 = black, the 4 px frame included); compare.py compares
 * them with the images of the design.
 *
 * Usage: harness [out-dir]. Exit status 0 = every check passed. The date of the design is Thursday 3 December 2026. */
#define _GNU_SOURCE
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "lvgl.h"
#include "font.h"
#include "widget.h"
#include "widget/simple_date.h"
#include "widget_frame.h"
#include "simple_date_model.h"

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

/* The wall clock of the widget: simple_date.c calls time(NULL), and this definition answers instead of the C library's. */
static time_t g_now;
time_t time(time_t *t)
{
    if (t != NULL)
        *t = g_now;
    return g_now;
}

static widget_t g_widget = { .type = WIDGET_TYPE_SIMPLE_DATE, .pos_x = BOX_X, .pos_y = BOX_Y, .width = 250, .height = 200 };
esp_err_t get_widget_by_type(const widget_type_t type, widget_t **w)
{
    if (type != WIDGET_TYPE_SIMPLE_DATE)
        return ESP_FAIL;
    *w = &g_widget;
    return ESP_OK;
}
bool widget_is_drawn(const widget_t *w) { return w != NULL && w->lv_obj != NULL && w->child != NULL; }

/* UTC noon of a calendar day: the harness runs with TZ=UTC. */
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

#define THURSDAY_3 at(2026, 12, 3, 12, 0)        /* the date of the images of the design */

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

static int g_flushes;      /* how many times LVGL sent something to the display: what the e-paper would redraw */

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    (void)a;
    g_flushes++;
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

#define BOX_MAX ((W - BOX_X) * (H - BOX_Y))      /* the biggest box the display holds from the corner of the widget */
typedef struct { int w, h; unsigned char px[BOX_MAX]; } bitmap_t;
static bitmap_t g_bm_a, g_bm_b;     /* two snapshots to compare */

static void snapshot(bitmap_t *b, int w, int h)
{
    if (w > W - BOX_X || h > H - BOX_Y)
    {
        printf("FAIL %s:%d: a %dx%d box does not fit the display\n", __FILE__, __LINE__, w, h);
        exit(2);
    }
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

/* The bounding box of the ink in [x0, x1) x [y0, y1): returns false when there is none. */
static bool ink_box(const bitmap_t *b, int x0, int y0, int x1, int y1, int *minx, int *maxx, int *miny, int *maxy)
{
    bool any = false;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            if (b->px[y * b->w + x])
            {
                if (!any || x < *minx) *minx = x;
                if (!any || x > *maxx) *maxx = x;
                if (!any || y < *miny) *miny = y;
                if (!any || y > *maxy) *maxy = y;
                any = true;
            }
    return any;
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

static void erase_box(void)
{
    CHECK(widget_simple_date_erase() == ESP_OK);
    settle();
}

/* A fresh draw of the box at the given clock, then the data update, as the screen manager and the update manager do it. */
static void fresh(int w, int h, time_t now)
{
    if (g_widget.lv_obj != NULL)
        erase_box();
    g_widget.width = (uint16_t)w;
    g_widget.height = (uint16_t)h;
    g_now = now;
    CHECK(widget_simple_date_draw(g_screen) == ESP_OK);
    CHECK(widget_is_drawn(&g_widget));
    CHECK(widget_simple_date_update_data() == ESP_OK);
    settle();
}

/* ------------------------------------------------------------------ what the objects say */

#define SEL (LV_PART_MAIN | LV_STATE_DEFAULT)

static bool is_hidden(lv_obj_t *o) { return lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN); }

typedef struct {
    const char *name;               /* the base of the file names of the design: s, s_nodata, m, m_nodata */
    int w, h;                       /* the reference box of the class */
    bool nodata;
    /* The numbers of the tables of SPEC 8.5, copied, not computed. */
    int wd_x, wd_y, wd_w, wd_h;     /* weekday label */
    const lv_font_t *wd_font;
    const char *wd_text;
    int dy_x, dy_y, dy_w, dy_h;     /* day of the month label */
    const lv_font_t *dy_font;
    const char *dy_text;
    int rule_x, rule_y, rule_w, rule_h;
} spec_t;

static const spec_t specs[] = {
    { "s",        170, 170, false, 15, 13, 101, 28, &roboto_bold_24, "Thursday", 12, 54, 110, 113, &roboto_bold_96,  "03", 16, 54, 138, 2 },
    { "s_nodata", 170, 170, true,  15, 13,  18, 28, &roboto_bold_24, "--",       12, 54,  76, 113, &roboto_bold_96,  "--", 16, 54, 138, 2 },
    { "m",        250, 200, false, 15, 12, 118, 32, &roboto_bold_28, "Thursday", 10, 52, 146, 150, &roboto_bold_128, "03", 16, 56, 218, 2 },
    { "m_nodata", 250, 200, true,  14, 12,  22, 32, &roboto_bold_28, "--",       10, 52, 100, 150, &roboto_bold_128, "--", 16, 56, 218, 2 },
};

static void check_label(lv_obj_t *o, int x, int y, int w, int h, const lv_font_t *font, const char *text, const char *what)
{
    int before = g_failed;

    CHECK(!is_hidden(o));
    CHECK_INT(lv_obj_get_x(o), x);
    CHECK_INT(lv_obj_get_y(o), y);
    CHECK_INT(lv_obj_get_width(o), w);
    CHECK_INT(lv_obj_get_height(o), h);
    CHECK_STR(lv_label_get_text(o), text);
    CHECK(lv_obj_get_style_text_font(o, SEL) == font);
    CHECK(lv_color_eq(lv_obj_get_style_text_color(o, SEL), lv_color_black()));
    if (g_failed != before)
        printf("  (object: %s)\n", what);
}

/* The box itself: no padding, no theme border, the frame on the right and at the bottom only (or none on a big box). */
static void check_box(int w, int h)
{
    lv_obj_t *box = g_widget.lv_obj;
    const bool frame = widget_frame_wanted(w, h);

    CHECK_INT(lv_obj_get_x(box), BOX_X);
    CHECK_INT(lv_obj_get_y(box), BOX_Y);
    CHECK_INT(lv_obj_get_width(box), w);
    CHECK_INT(lv_obj_get_height(box), h);
    CHECK_INT(lv_obj_get_style_border_width(box, SEL), frame ? WIDGET_FRAME_WIDTH : 0);
    if (frame)
        CHECK_INT(lv_obj_get_style_border_side(box, SEL), LV_BORDER_SIDE_RIGHT | LV_BORDER_SIDE_BOTTOM);
    CHECK_INT(lv_obj_get_style_pad_left(box, SEL), 0);
    CHECK_INT(lv_obj_get_style_pad_top(box, SEL), 0);
    /* the frame is inside the box and takes nothing from the content: what it takes is given back by the padding of its two sides */
    CHECK_INT(lv_obj_get_style_pad_right(box, SEL), frame ? -WIDGET_FRAME_WIDTH : 0);
    CHECK_INT(lv_obj_get_style_pad_bottom(box, SEL), frame ? -WIDGET_FRAME_WIDTH : 0);
    CHECK_INT(lv_obj_get_style_bg_opa(box, SEL), LV_OPA_TRANSP);
    CHECK(!lv_obj_has_flag(box, LV_OBJ_FLAG_SCROLLABLE));
    CHECK_INT(lv_obj_get_child_count(box), 3);
}

static void check_objects(const spec_t *s, int w, int h, const char *what)
{
    simple_date_t *c = (simple_date_t *)g_widget.child;

    CHECK(c != NULL);
    if (c == NULL)
        return;
    check_box(w, h);
    check_label(c->day_of_week_label, s->wd_x, s->wd_y, s->wd_w, s->wd_h, s->wd_font, s->wd_text, what);
    check_label(c->day_of_month_label, s->dy_x, s->dy_y, s->dy_w, s->dy_h, s->dy_font, s->dy_text, what);

    int before = g_failed;
    CHECK(!is_hidden(c->rule));
    CHECK_INT(lv_obj_get_x(c->rule), s->rule_x);
    CHECK_INT(lv_obj_get_y(c->rule), s->rule_y);
    CHECK_INT(lv_obj_get_width(c->rule), s->rule_w);
    CHECK_INT(lv_obj_get_height(c->rule), s->rule_h);
    CHECK(lv_color_eq(lv_obj_get_style_bg_color(c->rule, SEL), lv_color_black()));
    CHECK_INT(lv_obj_get_style_bg_opa(c->rule, SEL), LV_OPA_COVER);
    CHECK_INT(lv_obj_get_style_radius(c->rule, SEL), 0);
    CHECK_INT(lv_obj_get_style_border_width(c->rule, SEL), 0);
    CHECK_INT(lv_obj_get_style_pad_left(c->rule, SEL), 0);
    CHECK_INT(lv_obj_get_style_pad_right(c->rule, SEL), 0);
    CHECK_INT(lv_obj_get_style_pad_top(c->rule, SEL), 0);
    CHECK_INT(lv_obj_get_style_pad_bottom(c->rule, SEL), 0);
    /* the rule stops 16 px from the right edge of the box, whatever its width */
    CHECK_INT(lv_obj_get_x(c->rule) + lv_obj_get_width(c->rule), w - 16);
    if (g_failed != before)
        printf("  (object: %s rule)\n", what);
}

/* The frame in the pixels: 4 black columns on the right and 4 black rows at the bottom, and the date inside. A big box has none. */
static void check_frame_pixels(const bitmap_t *b)
{
    const int w = b->w, h = b->h;

    if (!widget_frame_wanted(w, h))
    {
        CHECK_INT(black_count(b, w - WIDGET_FRAME_WIDTH, 0, w, h), 0);
        CHECK_INT(black_count(b, 0, h - WIDGET_FRAME_WIDTH, w, h), 0);
        return;
    }
    CHECK_INT(black_count(b, w - WIDGET_FRAME_WIDTH, 0, w, h), WIDGET_FRAME_WIDTH * h);
    CHECK_INT(black_count(b, 0, h - WIDGET_FRAME_WIDTH, w, h), WIDGET_FRAME_WIDTH * w);
    CHECK(black_count(b, 0, 0, w - WIDGET_FRAME_WIDTH, h - WIDGET_FRAME_WIDTH) > 0);
}

static void check_state(const spec_t *s)
{
    char what[80];

    snprintf(what, sizeof what, "%s", s->name);
    fresh(s->w, s->h, s->nodata ? 0 : THURSDAY_3);
    check_objects(s, s->w, s->h, what);

    snapshot(&g_bm_a, s->w, s->h);
    check_frame_pixels(&g_bm_a);
    /* the rule is solid: its 2 rows are black from x = 16 to w - 16 and white just outside */
    CHECK_INT(black_count(&g_bm_a, s->rule_x, s->rule_y, s->rule_x + s->rule_w, s->rule_y + 2), s->rule_w * 2);
    CHECK_INT(black_count(&g_bm_a, 0, s->rule_y, s->rule_x, s->rule_y + 2), 0);
    CHECK_INT(black_count(&g_bm_a, s->rule_x + s->rule_w, s->rule_y, s->w - WIDGET_FRAME_WIDTH, s->rule_y + 2), 0);
    write_pbm(s->name, &g_bm_a);
}

/* ------------------------------------------------------------------ the class rule */

typedef struct { int w, h; simple_date_class_t cls; } class_case_t;
static const class_case_t class_cases[] = {
    { 170, 170, SIMPLE_DATE_S }, { 249, 200, SIMPLE_DATE_S }, { 250, 199, SIMPLE_DATE_S }, { 250, 200, SIMPLE_DATE_M },
    { 249, 199, SIMPLE_DATE_S }, { 251, 201, SIMPLE_DATE_M }, { 400, 300, SIMPLE_DATE_M }, { 792, 199, SIMPLE_DATE_S },
    { 249, 472, SIMPLE_DATE_S }, { 480, 320, SIMPLE_DATE_M }, { 792, 472, SIMPLE_DATE_M }, { 200, 400, SIMPLE_DATE_S },
};

/* The class the widget chose, read from what it drew: the fonts. */
static void test_classes(void)
{
    for (size_t i = 0; i < sizeof class_cases / sizeof class_cases[0]; i++)
    {
        const class_case_t *k = &class_cases[i];
        const bool m = k->cls == SIMPLE_DATE_M;
        const int ref_h = m ? 200 : 170;                                 /* the reference box of the class */
        const int frame = widget_frame_wanted(k->w, k->h) ? WIDGET_FRAME_WIDTH : 0;
        simple_date_t *c;

        CHECK_INT(simple_date_class(k->w, k->h), k->cls);                /* the model says the same */
        fresh(k->w, k->h, THURSDAY_3);
        c = (simple_date_t *)g_widget.child;
        CHECK(lv_obj_get_style_text_font(c->day_of_week_label, SEL) == (m ? &roboto_bold_28 : &roboto_bold_24));
        CHECK(lv_obj_get_style_text_font(c->day_of_month_label, SEL) == (m ? &roboto_bold_128 : &roboto_bold_96));
        CHECK_INT(lv_obj_get_y(c->rule), m ? 56 : 54);
        CHECK_INT(lv_obj_get_width(c->rule), k->w - 32);                 /* it stretches to 16 px from the right edge */
        CHECK_INT(lv_obj_get_x(c->day_of_month_label), m ? 10 : 12);
        /* anchored to the top left corner: a box bigger than the reference leaves the rest empty (nothing is scaled) */
        snapshot(&g_bm_a, k->w, k->h);
        int minx = 0, maxx = 0, miny = 0, maxy = 0;
        CHECK(ink_box(&g_bm_a, 0, 0, k->w - frame, k->h - frame, &minx, &maxx, &miny, &maxy));
        CHECK(maxx + 1 <= k->w - 16);
        CHECK(maxy < ref_h);
        if (k->w == 400 && k->h == 300)
            write_pbm("class_400x300", &g_bm_a);
    }
}

/* ------------------------------------------------------------------ the widest texts */

static const char *const weekday_names[7] = { "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday" };

static void test_widths(void)
{
    /* The room of the SPEC ("Largeurs maximales"): the widest name of the day reaches 124 px (S) / 145 px (M) from its anchor (the left of
     * the label: the right edge of its ink), with 138 / 218 available; the right edge of the ink of the day of the month is at 119 px (S) /
     * 154 px (M) of the box, limit 154 / 234. The label box is one pixel wider than the ink (the right bearing of the last letter). */
    static const struct { const char *cls; int w, h; int name_wanted, name_room, edge_wanted, edge_limit; } cls[2] = {
        { "S", 170, 170, 124, 138, 119, 154 },
        { "M", 250, 200, 145, 218, 154, 234 },
    };

    for (int k = 0; k < 2; k++)
    {
        int widest = 0, widest_label = 0, widest_ink = 0, edge = 0;
        char widest_name[16] = "";
        int rule_y = k == 0 ? 54 : 56;

        for (int d = 0; d < 7; d++)
        {
            fresh(cls[k].w, cls[k].h, at(2026, 12, 7 + d, 12, 0));                  /* 7 December 2026 is a Monday */
            simple_date_t *c = (simple_date_t *)g_widget.child;
            CHECK_STR(lv_label_get_text(c->day_of_week_label), weekday_names[d]);
            const int lx = lv_obj_get_x(c->day_of_week_label);
            const int lw = lv_obj_get_width(c->day_of_week_label);
            snapshot(&g_bm_a, cls[k].w, cls[k].h);
            int minx = 0, maxx = 0, miny = 0, maxy = 0;
            CHECK(ink_box(&g_bm_a, 0, 0, cls[k].w - WIDGET_FRAME_WIDTH, rule_y, &minx, &maxx, &miny, &maxy));
            const int reach = maxx + 1 - lx;
            if (reach > widest)
            {
                widest = reach;
                widest_label = lw;
                strcpy(widest_name, weekday_names[d]);
            }
            if (maxx - minx + 1 > widest_ink)
                widest_ink = maxx - minx + 1;
            CHECK(lx + lw <= cls[k].w - 16);                                        /* the label is inside the right margin */
            CHECK(lw <= cls[k].name_room);
            CHECK(maxx + 1 <= cls[k].w - 16);                                       /* and so is the ink */
        }
        /* Within one pixel of the number of the SPEC: its tool and LVGL do not count the last pixel of the widest name the same way (the S number is
         * the reach from the anchor, 124, the M number is the width of the ink, 145, where the reach is 146). What decides is the room. */
        CHECK(abs(widest - cls[k].name_wanted) <= 1);
        CHECK(widest <= cls[k].name_room);

        for (int day = 1; day <= 31; day++)
        {
            char want[16];
            fresh(cls[k].w, cls[k].h, at(2027, 1, day, 12, 0));                     /* January: 31 days */
            simple_date_t *c = (simple_date_t *)g_widget.child;
            snprintf(want, sizeof want, "%02d", day);
            CHECK_STR(lv_label_get_text(c->day_of_month_label), want);
            snapshot(&g_bm_a, cls[k].w, cls[k].h);
            int minx = 0, maxx = 0, miny = 0, maxy = 0;
            CHECK(ink_box(&g_bm_a, 0, rule_y + 2, cls[k].w - WIDGET_FRAME_WIDTH, cls[k].h - WIDGET_FRAME_WIDTH, &minx, &maxx, &miny, &maxy));
            if (maxx + 1 > edge)
                edge = maxx + 1;                                                    /* the edge: one past the last column of ink */
            CHECK(maxx + 1 <= cls[k].edge_limit);
            CHECK(maxy < cls[k].h - WIDGET_FRAME_WIDTH);                            /* the digits stay clear of the frame */
        }
        printf("  class %s: widest name %s reaches %d px from its anchor (SPEC %d, room %d; label box %d px, ink %d px wide); "
                "right edge of the digits %d px (SPEC %d, limit %d)\n",
                cls[k].cls, widest_name, widest, cls[k].name_wanted, cls[k].name_room, widest_label, widest_ink, edge,
                cls[k].edge_wanted, cls[k].edge_limit);
        CHECK_INT(edge, cls[k].edge_wanted);
    }
}

/* ------------------------------------------------------------------ transitions of a living widget */

static void test_transitions(void)
{
    /* a date, no data, a date: the same pixels as fresh draws of each state (the dashes leave nothing behind) */
    for (int k = 0; k < 2; k++)
    {
        const int w = k ? 250 : 170, h = k ? 200 : 170;
        bitmap_t date, dash;

        fresh(w, h, THURSDAY_3);
        snapshot(&date, w, h);
        fresh(w, h, 0);
        snapshot(&dash, w, h);
        CHECK(!same_bitmap(&date, &dash));

        fresh(w, h, THURSDAY_3);
        g_now = 0;                                                  /* the clock is lost */
        CHECK(widget_simple_date_update_data() == ESP_OK);
        settle();
        snapshot(&g_bm_a, w, h);
        CHECK(same_bitmap(&g_bm_a, &dash));
        simple_date_t *c = (simple_date_t *)g_widget.child;
        CHECK_STR(lv_label_get_text(c->day_of_week_label), "--");
        CHECK_STR(lv_label_get_text(c->day_of_month_label), "--");

        g_now = THURSDAY_3;                                         /* the clock is set again */
        CHECK(widget_simple_date_update_data() == ESP_OK);
        settle();
        snapshot(&g_bm_a, w, h);
        CHECK(same_bitmap(&g_bm_a, &date));

        /* a new day: Friday 4 December at midnight and one minute (the window of the template) */
        g_now = at(2026, 12, 4, 0, 1);
        CHECK(widget_simple_date_update_data() == ESP_OK);
        settle();
        snapshot(&g_bm_a, w, h);
        c = (simple_date_t *)g_widget.child;
        CHECK_STR(lv_label_get_text(c->day_of_week_label), "Friday");
        CHECK_STR(lv_label_get_text(c->day_of_month_label), "04");
        fresh(w, h, at(2026, 12, 4, 0, 1));
        snapshot(&g_bm_b, w, h);
        CHECK(same_bitmap(&g_bm_a, &g_bm_b));
    }

    /* the dates around midnight: the minute before is still Thursday 03, the minute after is Friday 04 (local time is UTC here) */
    fresh(250, 200, at(2026, 12, 3, 23, 59));
    {
        simple_date_t *c = (simple_date_t *)g_widget.child;
        CHECK_STR(lv_label_get_text(c->day_of_week_label), "Thursday");
        CHECK_STR(lv_label_get_text(c->day_of_month_label), "03");
        g_now = at(2026, 12, 4, 0, 0);
        CHECK(widget_simple_date_update_data() == ESP_OK);
        CHECK_STR(lv_label_get_text(c->day_of_week_label), "Friday");
        CHECK_STR(lv_label_get_text(c->day_of_month_label), "04");
    }

    /* a resize across the classes (the update of the layout: the size changed by PUT /api/ui/widgets), on ONE living box: every step ends
     * on the pixels of a fresh draw at that size. The references first, from fresh draws. */
    {
        static const int sizes[][2] = { { 170, 170 }, { 250, 200 }, { 480, 320 }, { 249, 200 }, { 250, 199 }, { 300, 220 } };
        enum { NSIZES = sizeof sizes / sizeof sizes[0] };
        static bitmap_t refs[NSIZES];
        static const int walk[] = { 1, 0, 2, 0, 1, 3, 4, 5, 0, 2, 1, 5, 3, 4, 2, 5, 0 };

        for (int i = 0; i < NSIZES; i++)
        {
            fresh(sizes[i][0], sizes[i][1], THURSDAY_3);
            snapshot(&refs[i], sizes[i][0], sizes[i][1]);
        }
        fresh(170, 170, THURSDAY_3);
        for (size_t n = 0; n < sizeof walk / sizeof walk[0]; n++)
        {
            const int i = walk[n], w = sizes[i][0], h = sizes[i][1];
            g_widget.width = (uint16_t)w;
            g_widget.height = (uint16_t)h;
            CHECK(widget_simple_date_update() == ESP_OK);
            settle();
            snapshot(&g_bm_a, w, h);
            CHECK(same_bitmap(&g_bm_a, &refs[i]));
            check_box(w, h);
        }
    }

    /* an update that changes nothing sends nothing to the display (the text is written only when it changed): the same day at another
     * hour, then the control: a new day does */
    fresh(250, 200, THURSDAY_3);
    {
        const int n = g_flushes;
        g_now = at(2026, 12, 3, 18, 30);
        CHECK(widget_simple_date_update_data() == ESP_OK);
        settle();
        CHECK_INT(g_flushes, n);
        g_now = at(2026, 12, 4, 0, 5);
        CHECK(widget_simple_date_update_data() == ESP_OK);
        settle();
        CHECK(g_flushes > n);
    }
}

/* ------------------------------------------------------------------ the life cycle */

static void test_lifecycle(void)
{
    /* before any draw: the data update and the layout update have nothing to work on, and say so */
    if (g_widget.lv_obj != NULL)
        erase_box();
    CHECK(g_widget.lv_obj == NULL && g_widget.child == NULL);
    CHECK(widget_simple_date_update_data() == ESP_FAIL);
    CHECK(widget_simple_date_update() == ESP_FAIL);
    CHECK(widget_simple_date_erase() == ESP_OK);                    /* nothing to erase is not an error */

    /* draw, erase: both pointers go (the next data update must not touch freed objects), and twice is harmless */
    fresh(250, 200, THURSDAY_3);
    CHECK(g_widget.lv_obj != NULL && g_widget.child != NULL);
    CHECK(widget_simple_date_erase() == ESP_OK);
    CHECK(g_widget.lv_obj == NULL && g_widget.child == NULL);
    CHECK(!widget_is_drawn(&g_widget));
    CHECK(widget_simple_date_update_data() == ESP_FAIL);
    CHECK(widget_simple_date_update() == ESP_FAIL);
    CHECK(widget_simple_date_erase() == ESP_OK);
    settle();

    /* a draw between two data updates shows the date of NOW at once: the update window is one hour a night, and a screen change at 14:00
     * draws the widget with no data update behind it (the old widget showed "Sunday" and "01" until the night) */
    for (int k = 0; k < 2; k++)
    {
        const int w = k ? 250 : 170, h = k ? 200 : 170;
        g_widget.width = (uint16_t)w;
        g_widget.height = (uint16_t)h;
        g_now = at(2026, 12, 3, 14, 0);
        CHECK(widget_simple_date_draw(g_screen) == ESP_OK);
        simple_date_t *c = (simple_date_t *)g_widget.child;
        CHECK_STR(lv_label_get_text(c->day_of_week_label), "Thursday");
        CHECK_STR(lv_label_get_text(c->day_of_month_label), "03");
        settle();
        snapshot(&g_bm_a, w, h);
        erase_box();

        /* and the dashes when the clock was never set, never LVGL's default "Text" */
        g_now = 0;
        CHECK(widget_simple_date_draw(g_screen) == ESP_OK);
        c = (simple_date_t *)g_widget.child;
        CHECK_STR(lv_label_get_text(c->day_of_week_label), "--");
        CHECK_STR(lv_label_get_text(c->day_of_month_label), "--");
        erase_box();

        /* a draw and the same draw followed by the data update are the same picture */
        fresh(w, h, at(2026, 12, 3, 14, 0));
        snapshot(&g_bm_b, w, h);
        CHECK(same_bitmap(&g_bm_a, &g_bm_b));
    }

    /* the edge of the clock test: 99 999 is "never set", 100 000 is a date (Friday 2 January 1970) */
    fresh(250, 200, 99999);
    {
        simple_date_t *c = (simple_date_t *)g_widget.child;
        CHECK_STR(lv_label_get_text(c->day_of_week_label), "--");
        g_now = 100000;
        CHECK(widget_simple_date_update_data() == ESP_OK);
        CHECK_STR(lv_label_get_text(c->day_of_week_label), "Friday");
        CHECK_STR(lv_label_get_text(c->day_of_month_label), "02");
    }

    /* a big box (480 x 320 and more): no frame pixels, the content of the class M where it always is */
    fresh(480, 320, THURSDAY_3);
    {
        simple_date_t *c = (simple_date_t *)g_widget.child;
        check_box(480, 320);
        CHECK_INT(lv_obj_get_x(c->day_of_week_label), 15);
        CHECK_INT(lv_obj_get_width(c->rule), 448);
        snapshot(&g_bm_a, 480, 320);
        CHECK_INT(black_count(&g_bm_a, 476, 0, 480, 320), 0);
        CHECK_INT(black_count(&g_bm_a, 0, 316, 480, 320), 0);
        write_pbm("m_big", &g_bm_a);
    }
    erase_box();
}

/* The fonts the layout is made for are the ones of the firmware: line heights of the design, and the glyphs the widget can write. */
static void test_fonts(void)
{
    CHECK_INT(lv_font_get_line_height(&roboto_bold_24), 28);
    CHECK_INT(lv_font_get_line_height(&roboto_bold_28), 32);
    CHECK_INT(lv_font_get_line_height(&roboto_bold_96), 113);
    CHECK_INT(lv_font_get_line_height(&roboto_bold_128), 150);

    /* every character the widget can write exists in the fonts that draw it (a missing one would be drawn as a square, or freeze the
     * LVGL task: the fonts are their own fallback): the English names, the digits and the dash */
    const lv_font_t *weekday_fonts[2] = { &roboto_bold_24, &roboto_bold_28 };
    const lv_font_t *day_fonts[2] = { &roboto_bold_96, &roboto_bold_128 };
    for (int f = 0; f < 2; f++)
    {
        for (int d = 0; d < 7; d++)
            for (const char *p = weekday_names[d]; *p; p++)
            {
                lv_font_glyph_dsc_t g;
                memset(&g, 0, sizeof g);
                CHECK(lv_font_get_glyph_dsc(weekday_fonts[f], &g, (uint32_t)*p, 0));
                CHECK(g.resolved_font == weekday_fonts[f]);
            }
        for (const char *p = "0123456789-"; *p; p++)
        {
            lv_font_glyph_dsc_t g;
            memset(&g, 0, sizeof g);
            CHECK(lv_font_get_glyph_dsc(day_fonts[f], &g, (uint32_t)*p, 0));
            CHECK(g.resolved_font == day_fonts[f]);
            memset(&g, 0, sizeof g);
            CHECK(lv_font_get_glyph_dsc(weekday_fonts[f], &g, (uint32_t)*p, 0));       /* the dash of "--" is also a weekday */
            CHECK(g.resolved_font == weekday_fonts[f]);
        }
    }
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
        const int sizes[2][2] = { { 170, 170 }, { 250, 200 } };
        fresh(sizes[i % 2][0], sizes[i % 2][1], i % 3 ? at(2026, 12, 1 + i % 28, 12, 0) : 0);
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
    CHECK(worst < 4096);                            /* four objects and two texts */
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
    for (size_t i = 0; i < sizeof specs / sizeof specs[0]; i++)
        check_state(&specs[i]);
    printf("  objects and pixels of the 4 states: %d checks so far\n", g_checks);
    test_classes();
    printf("  class rule: %d checks so far\n", g_checks);
    test_widths();
    printf("  widths: %d checks so far\n", g_checks);
    test_transitions();
    printf("  transitions: %d checks so far\n", g_checks);
    test_lifecycle();
    test_memory();

    printf("simple_date render: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
