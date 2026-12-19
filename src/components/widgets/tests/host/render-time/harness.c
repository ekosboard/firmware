/* Host render of the real clock (widget/clock.c, clock_model.c) on the real LVGL 9.2.2 with the real fonts and the board's display
 * setup (800 x 480, I1, no antialiasing), in the three layout classes, in 24 h and in 12 h, at the times that matter (midnight, 9:05,
 * noon, 23:59). Writes each box as a P4 PBM (1 = black) and checks the geometry: the AM/PM label and the other labels stay inside the
 * box (8 px clear on the right and at the bottom: the frame covers the last 4) and never overlap.
 *
 * Usage: harness <out-dir> [24h-only]   (built twice by run.sh: with the current sources, and with those of the release before the
 * time format, -DBASELINE, to compare the 24 h render pixel by pixel). Exit status 0 = every check passed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "lvgl.h"
#include "widget.h"
#include "widget/clock.h"
#ifndef BASELINE
#include "time_format.h"
#endif

#define W 800
#define H 480

static int g_checks, g_failed;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static uint8_t g_buf[W * H / 8 + 8];
static uint8_t g_fb[W * H / 8];
static widget_t g_widget = { .type = WIDGET_TYPE_CLOCK };
static const char *g_style = "paper";
static bool g_synced = true;
static time_t g_shown;

esp_err_t get_widget_by_type(const widget_type_t type, widget_t **w) { (void)type; *w = &g_widget; return ESP_OK; }
const char *widget_config_list_get_value(widget_config_t *head, const char *key) { (void)head; (void)key; return g_style; }
bool widget_schedule_time_is_synced(void) { return g_synced; }
time_t widget_schedule_display_time(void) { return g_shown; }

static uint32_t tick_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)(t.tv_sec * 1000u + t.tv_nsec / 1000000u); }
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px) { (void)a; memcpy(g_fb, px + 8, sizeof g_fb); lv_display_flush_ready(d); }
static int black(int x, int y) { return ((g_fb[y * (W / 8) + x / 8] >> (7 - x % 8)) & 1) == 0; }

static void write_box(const char *path, int w, int h)
{
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(2); }
    fprintf(f, "P4\n%d %d\n", w, h);
    for (int y = 0; y < h; y++)
        for (int bx = 0; bx < (w + 7) / 8; bx++)
        {
            int b = 0;
            for (int i = 0; i < 8; i++)
                b = (b << 1) | ((bx * 8 + i < w) ? black(g_widget.pos_x + bx * 8 + i, g_widget.pos_y + y) : 0);
            fputc(b, f);
        }
    fclose(f);
}

/* the labels of the clock as the geometry check reads them: a child of the box is a label (the rule is not) */
static void check_geometry(const char *name, lv_obj_t *box, int w, int h)
{
    const int clear_r = w - 8, clear_b = h - 8;
    lv_area_t areas[8];
    const char *texts[8];
    int n = 0;
    for (uint32_t i = 0; i < lv_obj_get_child_count(box) && n < 8; i++)
    {
        lv_obj_t *c = lv_obj_get_child(box, (int32_t)i);
        if (!lv_obj_has_class(c, &lv_label_class) || lv_obj_has_flag(c, LV_OBJ_FLAG_HIDDEN))
            continue;
        const char *t = lv_label_get_text(c);
        if (t[0] == '\0')
            continue;
        lv_obj_get_coords(c, &areas[n]);
        areas[n].x1 -= g_widget.pos_x; areas[n].x2 -= g_widget.pos_x;
        areas[n].y1 -= g_widget.pos_y; areas[n].y2 -= g_widget.pos_y;
        texts[n++] = t;
    }
    for (int i = 0; i < n; i++)
    {
        g_checks++;
        if (areas[i].x2 >= clear_r || areas[i].y2 >= clear_b || areas[i].x1 < 0)
        {
            g_failed++; printf("FAIL %s: label \"%s\" leaves the clear area (%d..%d, %d..%d) of %dx%d\n", name, texts[i], areas[i].x1, areas[i].x2, areas[i].y1, areas[i].y2, w, h);
        }
        /* the first label is the time: its box is as tall as its font (the lines below overlap it by design), so it is only checked against the edges */
        for (int j = i + 1; j < n && i > 0; j++)
        {
            g_checks++;
            /* "too close" is a gap under 6 px between two labels of the same line */
            if (areas[i].x1 - 6 <= areas[j].x2 && areas[j].x1 - 6 <= areas[i].x2 && areas[i].y1 <= areas[j].y2 && areas[j].y1 <= areas[i].y2)
            {
                g_failed++; printf("FAIL %s: labels \"%s\" and \"%s\" overlap or are under 6 px apart\n", name, texts[i], texts[j]);
            }
        }
    }
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: harness <out-dir> [24h-only]\n"); return 2; }
    const char *out = argv[1];
    const bool only24 = argc > 2 && strcmp(argv[2], "24h-only") == 0;
    setenv("TZ", "UTC", 1);
    tzset();
    lv_init();
    lv_tick_set_cb(tick_ms);
    lv_display_t *disp = lv_display_create(W, H);
    lv_display_set_flush_cb(disp, flush);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_I1);
    lv_display_set_antialiasing(disp, false);
    lv_display_set_buffers(disp, g_buf, NULL, sizeof g_buf, LV_DISPLAY_RENDER_MODE_DIRECT);

    static const struct { const char *name; int w, h; } sizes[] = { {"S", 200, 120}, {"M", 280, 160}, {"L", 360, 240}, {"Lbig", 480, 320} };
    static const struct { const char *name; int h, m; } times[] = { {"0000", 0, 0}, {"0905", 9, 5}, {"1200", 12, 0}, {"1257", 12, 57}, {"2359", 23, 59} };
    /* widest weekday and date of the clock (Wednesday, 30 September: the model writes "Wed 30 Sep" in S, "30 Sep" in M): 2026-09-30 is a Wednesday */
    static const int dates[][3] = { {30, 9, 2026}, {7, 12, 2026}, {31, 5, 2023} };     /* Wednesday 30 September, Monday 7 December, Wednesday 31 May (the widest line of class M) */
    const char *styles[] = { "paper", "block" };

    for (int fmt = 0; fmt < (only24 ? 1 : 2); fmt++)
    for (unsigned si = 0; si < sizeof sizes / sizeof sizes[0]; si++)
    for (unsigned ti = 0; ti < sizeof times / sizeof times[0]; ti++)
    for (unsigned di = 0; di < 3; di++)
    for (unsigned st = 0; st < 2; st++)
    {
        char name[96];
        snprintf(name, sizeof name, "%s_%s_%s_d%u_%s", fmt ? "12h" : "24h", sizes[si].name, times[ti].name, di, styles[st]);
#ifndef BASELINE
        time_format_set_current(fmt ? TIME_FORMAT_12H : TIME_FORMAT_24H);
#endif
        struct tm tm = { .tm_year = dates[di][2] - 1900, .tm_mon = dates[di][1] - 1, .tm_mday = dates[di][0], .tm_hour = times[ti].h, .tm_min = times[ti].m };
        g_shown = timegm(&tm);
        g_style = styles[st];
        g_widget.pos_x = 10; g_widget.pos_y = 10;
        g_widget.width = (uint16_t)sizes[si].w; g_widget.height = (uint16_t)sizes[si].h;

        lv_obj_t *scr = lv_obj_create(NULL);
        lv_obj_set_style_bg_color(scr, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
        lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
        lv_screen_load(scr);
        CHECK(widget_clock_draw(scr) == ESP_OK);
        for (int i = 0; i < 4; i++)
            lv_refr_now(NULL);
        lv_obj_update_layout(g_widget.lv_obj);
        char path[256];
        snprintf(path, sizeof path, "%s/%s.pbm", out, name);
        write_box(path, sizes[si].w, sizes[si].h);
        if (!only24)
            check_geometry(name, g_widget.lv_obj, sizes[si].w, sizes[si].h);
#ifndef BASELINE
        /* AM/PM is on the display in 12 h only, and only the digits of the time in the time label */
        lv_obj_t *time_label = lv_obj_get_child(g_widget.lv_obj, 1);
        const char *tt = lv_label_get_text(time_label);
        if (fmt == 0) CHECK(strlen(tt) == 5 && tt[2] == ':');
        else CHECK(strlen(tt) >= 4 && strlen(tt) <= 5 && strchr(tt, 'M') == NULL && tt[0] != '0');
#endif
        widget_clock_erase();
        lv_screen_load(lv_obj_create(NULL));
        lv_obj_delete(scr);
    }

    /* no time: "--:--", no AM/PM, in the two formats */
    for (int fmt = 0; fmt < (only24 ? 1 : 2); fmt++)
    for (unsigned si = 0; si < sizeof sizes / sizeof sizes[0]; si++)
    {
#ifndef BASELINE
        time_format_set_current(fmt ? TIME_FORMAT_12H : TIME_FORMAT_24H);
#endif
        g_synced = false;
        g_widget.width = (uint16_t)sizes[si].w; g_widget.height = (uint16_t)sizes[si].h;
        lv_obj_t *scr = lv_obj_create(NULL);
        lv_obj_set_style_bg_color(scr, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
        lv_screen_load(scr);
        widget_clock_draw(scr);
        for (int i = 0; i < 4; i++)
            lv_refr_now(NULL);
        char name[64], path[256];
        snprintf(name, sizeof name, "%s_%s_nodata", fmt ? "12h" : "24h", sizes[si].name);
        snprintf(path, sizeof path, "%s/%s.pbm", out, name);
        write_box(path, sizes[si].w, sizes[si].h);
        if (!only24)
            check_geometry(name, g_widget.lv_obj, sizes[si].w, sizes[si].h);
        widget_clock_erase();
        lv_screen_load(lv_obj_create(NULL));
        lv_obj_delete(scr);
        g_synced = true;
    }
    printf("clock render: %d checks, %d failures\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
