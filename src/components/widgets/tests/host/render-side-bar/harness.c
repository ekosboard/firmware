/* Host render of the real side_bar.c and side_bar_model.c on the real LVGL 9.2.2, with the board's display setup
 * (800 x 480, I1, direct render mode, no antialiasing). It draws the states of the design (SPEC 4.3 and 4.4), writes the
 * 80 x 480 strip of the bar as a P4 PBM (1 = black) and lists the areas LVGL sent to the flush callback (what the
 * e-paper driver would be given). Usage: harness <scenario> <out.pbm>. compare.py compares the strip with the design. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "lvgl.h"
#include "display/lv_display_private.h"
#include "UI.h"
#include "widget.h"
#include "widget/side_bar.h"
#include "screen_manager.h"

#define W 800
#define H 480

static uint8_t g_buf[W * H / 8 + 8];
static uint8_t g_fb[W * H / 8];
static int g_flushes;

static display_t g_display;
static widget_t g_widget = { .type = WIDGET_TYPE_SIDE_BAR, .pos_x = 720, .pos_y = 0, .width = 80, .height = 480 };
static widget_node_t g_node[MAX_SCREEN];

display_t *get_main_display(void) { return &g_display; }
bool lvgl_lock(int t) { (void)t; return true; }
void lvgl_unlock(void) { }
esp_err_t get_widget_by_type(const widget_type_t type, widget_t **w)
{
    if (type != WIDGET_TYPE_SIDE_BAR)
        return ESP_FAIL;
    *w = &g_widget;
    return ESP_OK;
}
bool widget_is_drawn(const widget_t *w) { return w != NULL && w->lv_obj != NULL && w->child != NULL; }

static int g_notified;
void notify_screen_manager(uint8_t action, uint8_t screen_id)
{
    g_notified++;
    printf("notify_screen_manager(action %u, screen %u)\n", action, screen_id);
}

static uint32_t tick_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000u + t.tv_nsec / 1000000u);
}

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    printf("flush %d: x %d..%d y %d..%d (%dx%d)%s\n", ++g_flushes, a->x1, a->x2, a->y1, a->y2,
            a->x2 - a->x1 + 1, a->y2 - a->y1 + 1, lv_display_flush_is_last(d) ? " last" : "");
    memcpy(g_fb, px + 8, sizeof g_fb);
    lv_display_flush_ready(d);
}

static int pixel_black(int x, int y)
{
    /* I1: one bit per pixel, most significant first; the palette of LVGL maps 0 to black and 1 to white */
    return ((g_fb[y * (W / 8) + x / 8] >> (7 - x % 8)) & 1) == 0;
}

static void write_strip(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f)
    {
        perror(path);
        exit(2);
    }
    fprintf(f, "P4\n80 480\n");
    for (int y = 0; y < H; y++)
    {
        for (int bx = 0; bx < 10; bx++)
        {
            int b = 0;
            for (int i = 0; i < 8; i++)
                b = (b << 1) | pixel_black(720 + bx * 8 + i, y);
            fputc(b, f);
        }
    }
    fclose(f);
}

/* LVGL refreshes until nothing is left to draw (the board's LVGL task calls lv_timer_handler in a loop) */
static void settle(void)
{
    for (int i = 0; i < 4; i++)
        lv_refr_now(NULL);
}

/* bit i of mask: screen i has widgets */
static void screens_configured(int mask)
{
    for (int i = 0; i < MAX_SCREEN; i++)
        g_display.screen[i].widget_display_list = (mask & (1 << i)) ? &g_node[i] : NULL;
}

static void show(int screen)
{
    g_display.active_screen = (uint8_t)screen;
    widget_side_bar_draw(g_display.screen[screen].lv_screen);
    lv_screen_load(g_display.screen[screen].lv_screen);
    settle();
}

int main(int argc, char **argv)
{
    if (argc < 3)
    {
        fprintf(stderr, "usage: harness <scenario> <out.pbm>\n");
        return 2;
    }
    const char *scenario = argv[1];

    setenv("TZ", "UTC", 1);
    tzset();
    lv_init();
    lv_tick_set_cb(tick_ms);
    lv_display_t *disp = lv_display_create(W, H);
    lv_display_set_flush_cb(disp, flush);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_I1);
    lv_display_set_antialiasing(disp, false);
    lv_display_set_buffers(disp, g_buf, NULL, sizeof g_buf, LV_DISPLAY_RENDER_MODE_DIRECT);

    g_display.lv_display = disp;
    for (int i = 0; i < MAX_SCREEN; i++)
    {
        g_display.screen[i].id = (uint8_t)i;
        g_display.screen[i].lv_screen = lv_obj_create(NULL);
        g_node[i].widget = &g_widget;
    }

    if (!strcmp(scenario, "ecran1")) { screens_configured(7); show(0); }
    else if (!strcmp(scenario, "ecran2")) { screens_configured(7); show(1); }
    else if (!strcmp(scenario, "ecran3")) { screens_configured(7); show(2); }
    else if (!strcmp(scenario, "deux")) { screens_configured(3); show(1); }
    else if (!strcmp(scenario, "un")) { screens_configured(1); show(0); }
    else
    {
        fprintf(stderr, "unknown scenario %s\n", scenario);
        return 2;
    }

    write_strip(argv[2]);
    printf("%s: %d flushes\n", scenario, g_flushes);
    return 0;
}
