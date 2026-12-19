/* Host render of the real side_bar.c and side_bar_model.c on the real LVGL 9.2.2, with the board's display setup
 * (800 x 480, I1, direct render mode, no antialiasing). It draws the states of the design (SPEC 4.3 and 4.4), writes the
 * 80 x 480 strip of the bar as a P4 PBM (1 = black) and lists the areas LVGL sent to the flush callback (what the
 * e-paper driver would be given). Usage: harness <scenario> <out.pbm> [bat=<percent>|bat=none] [time=<D>.<M>.<HH:MM>|time=none] [config] [syncfailed] [12h].
 * The scenario sets the
 * data of the design for its state (SPEC 4.4); an argument replaces one of them. compare.py compares the strip with
 * the design. */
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
#include "provider_manager.h"
#include "widget_schedule.h"
#include "side_bar_status.h"
#include "time_format.h"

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

/* the battery provider: a reading, or none (the provider is not there) */
static provider_data_t g_battery_data;
static bool g_battery_present;

esp_err_t provider_get(const char *name, const provider_data_t **out)
{
    if (strcmp(name, "battery") != 0 || !g_battery_present)
        return ESP_ERR_NOT_FOUND;
    *out = &g_battery_data;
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

static void set_battery(const char *value)
{
    memset(&g_battery_data, 0, sizeof g_battery_data);
    g_battery_present = strcmp(value, "none") != 0;
    if (!g_battery_present)
        return;
    g_battery_data.status = PROVIDER_STATUS_OK;
    g_battery_data.count = 1;
    strcpy(g_battery_data.values[0].key, "battery_pct");
    g_battery_data.values[0].type = PROVIDER_VAL_FLOAT;
    g_battery_data.values[0].val.f = (float)atof(value);
}

/* the time of the refresh: a UTC time (the harness runs with TZ=UTC), or none (the clock was never synchronised) */
static bool g_time_synced;
static time_t g_time_shown;

bool widget_schedule_time_is_synced(void) { return g_time_synced; }
time_t widget_schedule_display_time(void) { return g_time_shown; }

/* "9.11.14:32": day, month, time of an arbitrary year */
static void set_time(const char *value)
{
    int day, month, hour, min;

    g_time_synced = strcmp(value, "none") != 0;
    g_time_shown = 0;
    if (!g_time_synced)
        return;
    if (sscanf(value, "%d.%d.%d:%d", &day, &month, &hour, &min) != 4)
    {
        fprintf(stderr, "time=%s: want D.M.HH:MM or none\n", value);
        exit(2);
    }
    struct tm tm = { .tm_year = 126, .tm_mon = month - 1, .tm_mday = day, .tm_hour = hour, .tm_min = min };
    g_time_shown = timegm(&tm);
}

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

/* What the e-paper would be given when only one thing changes: another widget (a label at the top left of the screen)
 * always changes, so that the pass has something to draw and the bar reads its data again; then the bar's own data
 * change one by one. Every "flush" line below a "--" line is an area sent to the driver for that pass. */
static void pass(const char *what, const char *battery, const char *when)
{
    static lv_obj_t *other;
    static int n;
    char text[16];

    printf("-- %s\n", what);
    if (other == NULL)
    {
        other = lv_label_create(g_display.screen[0].lv_screen);
        lv_obj_set_pos(other, 10, 10);
    }
    snprintf(text, sizeof text, "other %d", ++n);
    lv_label_set_text(other, text);
    if (battery)
        set_battery(battery);
    if (when)
        set_time(when);
    settle();
}

static void partial_passes(void)
{
    pass("a pass with nothing changed in the bar", NULL, NULL);
    pass("the minute changes (14:32 -> 14:33)", NULL, "9.11.14:33");
    pass("the day changes (9 NOV -> 10 NOV)", NULL, "10.11.14:33");
    pass("the battery loses a point (86 -> 85)", "85", NULL);
    pass("the battery changes of glyph (85 -> 69)", "69", NULL);
    pass("the battery goes below 15 % (69 -> 12): inverted cell", "12", NULL);
    pass("the battery comes back (12 -> 86)", "86", NULL);
    pass("the reading is lost, and the time", "none", "none");
    set_battery("86");
    set_time("9.11.14:33");
    pass("back to a reading and a time", NULL, NULL);

    /* the alert box: what changes the flags changes at the next refresh, or at once when the bar is asked */
    side_bar_status_set_sync_failed(true);
    pass("the last synchronisation failed (read at the next refresh): Wi-Fi alert", NULL, NULL);
    side_bar_status_set_config(true);
    pass("config mode begins while the alert is up (the alert wins): nothing to draw in the bar", NULL, NULL);
    side_bar_status_set_sync_failed(false);
    pass("the next synchronisation worked: the alert gives way to the gear", NULL, NULL);
    side_bar_status_set_config(false);
    printf("-- config mode ends, the draw of the screen follows: nothing is asked of the bar yet\n");
    settle();
    pass("the next pass: the gear goes", NULL, NULL);
    printf("-- config mode begins while the widgets are on the display: the bar is asked at once (no other change)\n");
    side_bar_status_set_config(true);
    side_bar_status_refresh();
    settle();
    printf("-- config mode ends and the bar is asked at once\n");
    side_bar_status_set_config(false);
    side_bar_status_refresh();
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

    /* the data of the design for each state (SPEC 4.4), then the arguments */
    const char *battery = "86";
    const char *when = "9.11.14:32";
    int screens = 7, current = 0;
    bool partial = false;
    if (!strcmp(scenario, "ecran1")) { }
    else if (!strcmp(scenario, "ecran2")) { current = 1; }
    else if (!strcmp(scenario, "ecran3")) { current = 2; }
    else if (!strcmp(scenario, "batterie")) { battery = "12"; }
    else if (!strcmp(scenario, "deux")) { screens = 3; current = 1; battery = "100"; when = "10.11.08:05"; }
    else if (!strcmp(scenario, "un")) { screens = 1; battery = "23"; when = "10.11.08:05"; }
    else if (!strcmp(scenario, "config")) { current = 1; battery = "52"; side_bar_status_set_config(true); }
    else if (!strcmp(scenario, "wifi")) { battery = "62"; side_bar_status_set_sync_failed(true); }
    else if (!strcmp(scenario, "alertes")) { battery = "62"; side_bar_status_set_config(true); side_bar_status_set_sync_failed(true); }
    else if (!strcmp(scenario, "sansdonnees")) { battery = "none"; when = "none"; }
    else if (!strcmp(scenario, "partiel")) { partial = true; }
    else
    {
        fprintf(stderr, "unknown scenario %s\n", scenario);
        return 2;
    }
    for (int i = 3; i < argc; i++)
    {
        if (!strncmp(argv[i], "bat=", 4))
            battery = argv[i] + 4;
        else if (!strncmp(argv[i], "time=", 5))
            when = argv[i] + 5;
        else if (!strcmp(argv[i], "12h"))
            time_format_set_current(TIME_FORMAT_12H);
        else if (!strcmp(argv[i], "config"))
            side_bar_status_set_config(true);
        else if (!strcmp(argv[i], "syncfailed"))
            side_bar_status_set_sync_failed(true);
        else
        {
            fprintf(stderr, "unknown argument %s\n", argv[i]);
            return 2;
        }
    }
    set_battery(battery);
    set_time(when);
    screens_configured(screens);
    show(current);
    if (partial)
        partial_passes();

    write_strip(argv[2]);
    printf("%s: %d flushes\n", scenario, g_flushes);
    return 0;
}
