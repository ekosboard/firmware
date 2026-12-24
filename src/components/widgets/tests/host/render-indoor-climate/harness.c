/* Host test and render of the real widget/indoor_climate.c on the real LVGL 9.2.2 (the managed component of the tree) with the
 * real fonts, climate_model.c, air_quality.c and widget_frame.c, and a scripted sensor in place of the providers: the `units`
 * setting at the three layout classes (S, M, L) and a few sizes between and beyond them. What it checks:
 *   - the text of each label in metric and in imperial, and "key absent = metric" (an instance without the setting);
 *   - the INK of every visible object (measured by drawing it alone on the 1-bit panel, no antialiasing): it stays inside the box
 *     with the 8 px the frame needs on the right and at the bottom, and two objects never touch each other in imperial where
 *     they did not in metric (the comparison is made on the same reading and the same box).
 * Usage: harness [out-dir]. With an out-dir, each case writes <name>.pbm (the box of the widget, P4, 1 = black) and the table of
 * the boxes of the ink. Exit status 0 = every check passed. The readings are synthetic. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "lvgl.h"
#include "widget.h"
#include "widget/indoor_climate.h"
#include "data_provider.h"
#include "provider_manager.h"
#include "widget_schedule.h"
#include "nvs.h"
#ifndef BASELINE
#include "time_format.h"
#endif

#define W 800
#define H 480

static int g_checks, g_failed;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_STR(a, b) do { const char *x_ = (a), *y_ = (b); g_checks++; if (strcmp(x_, y_) != 0) { g_failed++; \
    printf("FAIL %s:%d: %s is \"%s\", wanted \"%s\"\n", __FILE__, __LINE__, #a, x_, y_); } } while (0)

/* ------------------------------------------------------------------ the platform */

static char g_log[1 << 14];
static size_t g_log_used;
void harness_log(const char *level, const char *tag, const char *fmt, ...)
{
    va_list ap;
    if (g_log_used + 400 >= sizeof(g_log))
        return;
    g_log_used += (size_t)snprintf(g_log + g_log_used, 64, "%s (%s) ", level, tag);
    va_start(ap, fmt);
    g_log_used += (size_t)vsnprintf(g_log + g_log_used, 330, fmt, ap);
    va_end(ap);
    g_log[g_log_used++] = '\n';
    g_log[g_log_used] = '\0';
}
static void log_reset(void) { g_log_used = 0; g_log[0] = '\0'; }

const char *esp_err_to_name(esp_err_t e) { (void)e; return "ERR"; }

static widget_t g_widget = { .type = WIDGET_TYPE_INDOOR_CLIMATE, .pos_x = 8, .pos_y = 8, .width = 400, .height = 240 };
esp_err_t get_widget_by_type(const widget_type_t type, widget_t **w)
{
    if (type != WIDGET_TYPE_INDOOR_CLIMATE)
        return ESP_FAIL;
    *w = &g_widget;
    return ESP_OK;
}

/* the sensor: a BME690 with a scripted reading (or an error) */
static bool g_sensor_ok = true;
static provider_data_t g_data;
static void set_reading(float t, float h, float p, float gas)
{
    memset(&g_data, 0, sizeof(g_data));
    g_data.status = PROVIDER_STATUS_OK;
    const char *keys[] = { "temperature", "humidity", "pressure", "gas_resistance", "gas_profile" };
    const float vals[] = { t, h, p, gas, 1.0f };
    for (int i = 0; i < 5; i++)
    {
        snprintf(g_data.values[i].key, sizeof(g_data.values[i].key), "%s", keys[i]);
        g_data.values[i].type = PROVIDER_VAL_FLOAT;
        g_data.values[i].val.f = vals[i];
    }
    g_data.count = 5;
}
esp_err_t provider_get_status(const char *name, provider_status_t *status)
{
    if (strcmp(name, "bme690") != 0)
        return ESP_ERR_NOT_FOUND;
    *status = PROVIDER_STATUS_OK;
    return ESP_OK;
}
esp_err_t provider_get(const char *name, const provider_data_t **out)
{
    if (strcmp(name, "bme690") != 0 || !g_sensor_ok)
        return ESP_FAIL;
    *out = &g_data;
    return ESP_OK;
}
esp_err_t provider_data_get_float(const provider_data_t *d, const char *key, float *out)
{
    for (int i = 0; i < d->count; i++)
        if (strcmp(d->values[i].key, key) == 0)
        {
            *out = d->values[i].val.f;
            return ESP_OK;
        }
    return ESP_ERR_NOT_FOUND;
}
bool widget_schedule_time_is_synced(void) { return true; }
static time_t g_time = 1766000000;     /* a fixed time, UTC (19:33); the 12 h scenario sets others */
time_t widget_schedule_display_time(void) { return g_time; }
esp_err_t nvs_open(const char *ns, nvs_open_mode_t m, nvs_handle_t *h) { (void)ns; (void)m; (void)h; return ESP_FAIL; }
esp_err_t nvs_get_blob(nvs_handle_t h, const char *k, void *o, size_t *l) { (void)h; (void)k; (void)o; (void)l; return ESP_FAIL; }
esp_err_t nvs_set_blob(nvs_handle_t h, const char *k, const void *v, size_t l) { (void)h; (void)k; (void)v; (void)l; return ESP_FAIL; }
esp_err_t nvs_commit(nvs_handle_t h) { (void)h; return ESP_FAIL; }
void nvs_close(nvs_handle_t h) { (void)h; }

/* ------------------------------------------------------------------ the display */

static uint8_t g_buf[W * H / 8 + 8];
static uint8_t g_fb[W * H / 8];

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

static void write_box(const char *dir, const char *name, int x0, int y0, int w, int h)
{
    if (dir == NULL)
        return;
    char path[400];
    snprintf(path, sizeof path, "%s/%s.pbm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f)
    {
        perror(path);
        exit(2);
    }
    fprintf(f, "P4\n%d %d\n", w, h);
    for (int y = 0; y < h; y++)
        for (int bx = 0; bx < (w + 7) / 8; bx++)
        {
            int b = 0;
            for (int i = 0; i < 8; i++)
                b = (b << 1) | ((bx * 8 + i < w) ? pixel_black(x0 + bx * 8 + i, y0 + y) : 0);
            fputc(b, f);
        }
    fclose(f);
}

/* ------------------------------------------------------------------ the ink of each object */

#define MAX_OBJ 40

typedef struct { bool shown; int x0, y0, x1, y1; char text[24]; } ink_t;      /* x1, y1 included; box-relative */
typedef struct { int n; ink_t o[MAX_OBJ]; int right, bottom; } inks_t;

static bool visible(lv_obj_t *o) { return !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN); }

static void measure(inks_t *r)
{
    lv_obj_t *box = g_widget.lv_obj;
    int bw = g_widget.width, bh = g_widget.height;
    uint32_t n = lv_obj_get_child_count(box);
    bool was[MAX_OBJ];
    memset(r, 0, sizeof(*r));
    for (uint32_t i = 0; i < n && i < MAX_OBJ; i++)
        was[i] = visible(lv_obj_get_child(box, (int32_t)i));
    /* the frame alone: what is black with every object hidden, to leave it out of the ink of the objects */
    static uint8_t frame[W * H / 8];
    for (uint32_t i = 0; i < n; i++)
        lv_obj_add_flag(lv_obj_get_child(box, (int32_t)i), LV_OBJ_FLAG_HIDDEN);
    settle();
    memcpy(frame, g_fb, sizeof frame);
    r->right = r->bottom = -1;
    for (uint32_t i = 0; i < n && i < MAX_OBJ; i++)
    {
        if (!was[i])
            continue;
        lv_obj_t *c = lv_obj_get_child(box, (int32_t)i);
        for (uint32_t k = 0; k < n; k++)
            lv_obj_add_flag(lv_obj_get_child(box, (int32_t)k), LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(c, LV_OBJ_FLAG_HIDDEN);
        settle();
        ink_t *o = &r->o[r->n];
        /* the frame is in every picture: take it out */
        o->x0 = o->y0 = 1 << 20;
        o->x1 = o->y1 = -1;
        for (int y = 0; y < bh; y++)
            for (int x = 0; x < bw; x++)
            {
                int px = g_widget.pos_x + x, py = g_widget.pos_y + y;
                int in_frame = ((frame[py * (W / 8) + px / 8] >> (7 - px % 8)) & 1) == 0;
                if (pixel_black(px, py) && !in_frame)
                {
                    if (x < o->x0) o->x0 = x;
                    if (y < o->y0) o->y0 = y;
                    if (x > o->x1) o->x1 = x;
                    if (y > o->y1) o->y1 = y;
                }
            }
        o->shown = o->x1 >= 0;
        if (lv_obj_check_type(c, &lv_label_class))
            snprintf(o->text, sizeof o->text, "%.23s", lv_label_get_text(c));
        else
            snprintf(o->text, sizeof o->text, "(bar %d)", r->n);
        if (o->shown)
        {
            if (o->x1 > r->right) r->right = o->x1;
            if (o->y1 > r->bottom) r->bottom = o->y1;
        }
        r->n++;
    }
    for (uint32_t i = 0; i < n && i < MAX_OBJ; i++)
        if (was[i])
            lv_obj_remove_flag(lv_obj_get_child(box, (int32_t)i), LV_OBJ_FLAG_HIDDEN);
    settle();
}

static bool overlap(const ink_t *a, const ink_t *b)
{
    return a->shown && b->shown && a->x0 <= b->x1 && b->x0 <= a->x1 && a->y0 <= b->y1 && b->y0 <= a->y1;
}

/* ------------------------------------------------------------------ cases */

static lv_obj_t *g_screen;
static const char *g_out;

static void set_units(const char *value)           /* NULL: the key is not in the list (an instance from before the setting) */
{
    widget_config_list_free(g_widget.config);
    g_widget.config = NULL;
    g_widget.config = widget_config_list_create_node(g_widget.config, "align_to_clock", "true");
    if (value != NULL)
        g_widget.config = widget_config_list_create_node(g_widget.config, "units", value);
}

static void place(int w, int h)
{
    if (g_widget.lv_obj != NULL)
        widget_indoor_climate_erase();
    g_widget.width = (uint16_t)w;
    g_widget.height = (uint16_t)h;
    lv_obj_clean(g_screen);
    log_reset();
    CHECK(widget_indoor_climate_draw(g_screen) == ESP_OK || !g_sensor_ok);
    settle();
}

static const ink_t *find(const inks_t *r, const char *text)
{
    for (int i = 0; i < r->n; i++)
        if (strcmp(r->o[i].text, text) == 0)
            return &r->o[i];
    return NULL;
}

typedef struct { const char *name; float t, h, p; } reading_t;
static const reading_t READINGS[] = {
    { "typical",  21.5f,  48.0f, 1013.0f },
    { "hot",      37.7f, 100.0f, 1100.0f },   /* imperial: 99.9, 32.48 */
    { "hotter",   85.0f, 100.0f, 1100.0f },   /* imperial: 185, 32.48 */
    { "cold",     -9.9f,   0.0f,  300.0f },   /* imperial: 14.2, 8.86 */
    { "coldest", -40.0f,   0.0f,  300.0f },   /* imperial: -40, 8.86 */
    { "wide",     18.8f,  88.0f,  988.0f },   /* imperial: 65.8, 29.18 */
};
#define N_READINGS (sizeof(READINGS) / sizeof(READINGS[0]))

typedef struct { const char *name; int w, h; } size_t_;
static const size_t_ SIZES[] = {
    { "S-200x160", 200, 160 },      /* the minimum */
    { "S-300x200", 300, 200 },
    { "S-399x239", 399, 239 },
    { "M-400x240", 400, 240 },      /* the default */
    { "M-400x319", 400, 319 },
    { "L-400x320", 400, 320 },
    { "M-784x295", 784, 295 },      /* the desk board */
    { "L-480x320", 480, 320 },      /* big: no frame */
    { "L-784x464", 784, 464 },
};
#define N_SIZES (sizeof(SIZES) / sizeof(SIZES[0]))

static void run_case(const reading_t *r, const size_t_ *sz, const char *units, inks_t *ink, const char *tag)
{
    set_units(units);
    set_reading(r->t, r->h, r->p, 20000.0f);
    place(sz->w, sz->h);
    measure(ink);
    if (g_out)
    {
        char name[160];
        snprintf(name, sizeof name, "%s_%s_%s_%s", sz->name, r->name, units ? units : "absent", tag);
        write_box(g_out, name, g_widget.pos_x, g_widget.pos_y, sz->w, sz->h);
    }
}

static void scenario_texts(void)
{
    /* the setting: absent, metric, imperial, unknown (metric, with a line in the log), empty (metric, no line) */
    const size_t_ *sizes[] = { &SIZES[3], &SIZES[0] };
    for (int s = 0; s < 2; s++)
    {
        const size_t_ *sz = sizes[s];
        bool big = sz->w >= 400;
        inks_t ink;
        run_case(&READINGS[0], sz, NULL, &ink, "t");
        CHECK(find(&ink, "21.5") && find(&ink, "\xC2\xB0" "C"));
        CHECK(big ? find(&ink, "1013") != NULL && find(&ink, "hPa") != NULL : find(&ink, "1013 hPa") != NULL);
        CHECK(strstr(g_log, "showing 21.5 \xC2\xB0" "C, 48 %, 1013 hPa") != NULL);
        CHECK(strstr(g_log, "is not metric or imperial") == NULL);

        run_case(&READINGS[0], sz, "metric", &ink, "t");
        CHECK(find(&ink, "21.5") && find(&ink, "\xC2\xB0" "C"));

        run_case(&READINGS[0], sz, "imperial", &ink, "t");
        CHECK(find(&ink, "70.7") && find(&ink, "\xC2\xB0" "F"));
        CHECK(find(&ink, "21.5") == NULL && find(&ink, "\xC2\xB0" "C") == NULL);
        CHECK(big ? find(&ink, "29.91") != NULL && find(&ink, "inHg") != NULL : find(&ink, "29.91 inHg") != NULL);
        CHECK(big ? find(&ink, "48") != NULL && find(&ink, "%") != NULL : find(&ink, "48 %") != NULL);   /* the humidity: as it was */
        CHECK(strstr(g_log, "showing 70.7 \xC2\xB0" "F, 48 %, 29.91 inHg") != NULL);

        run_case(&READINGS[0], sz, "Imperial", &ink, "t");
        CHECK(find(&ink, "70.7") != NULL);                              /* any case, like the weather widget */

        run_case(&READINGS[0], sz, "kelvin", &ink, "t");
        CHECK(find(&ink, "21.5") != NULL && find(&ink, "\xC2\xB0" "C") != NULL);
        CHECK(strstr(g_log, "setting units 'kelvin' is not metric or imperial: metric used") != NULL);

        run_case(&READINGS[0], sz, "", &ink, "t");
        CHECK(find(&ink, "21.5") != NULL);
        CHECK(strstr(g_log, "is not metric or imperial") == NULL);
    }

    /* the setting is read at every update: switching it on a drawn widget changes the text without a new draw */
    inks_t ink;
    run_case(&READINGS[0], &SIZES[3], "metric", &ink, "t");
    set_units("imperial");
    CHECK(widget_indoor_climate_update_data() == ESP_OK);
    settle();
    measure(&ink);
    CHECK(find(&ink, "70.7") && find(&ink, "inHg"));
    set_units(NULL);
    CHECK(widget_indoor_climate_update_data() == ESP_OK);
    measure(&ink);
    CHECK(find(&ink, "21.5") && find(&ink, "hPa"));

    /* no data: the dashes, the units of the setting stay where they were (nothing but the dashes and the corner change) */
    g_sensor_ok = false;
    run_case(&READINGS[0], &SIZES[3], "imperial", &ink, "nodata");
    CHECK(find(&ink, "No data") != NULL);
    g_sensor_ok = true;
}

static void scenario_layout(void)
{
    int pairs = 0;
    for (size_t si = 0; si < N_SIZES; si++)
    {
        int margin_m = 1 << 20, margin_f = 1 << 20;     /* the least room left to the right edge of the box, metric and imperial */
        for (size_t ri = 0; ri < N_READINGS; ri++)
        {
            const size_t_ *sz = &SIZES[si];
            const reading_t *r = &READINGS[ri];
            inks_t m, f;
            run_case(r, sz, "metric", &m, "a");
            run_case(r, sz, "imperial", &f, "a");
            bool frame = !(sz->w >= 480 && sz->h >= 320);
            int clear = frame ? 8 : 0;      /* a content that reaches the last 4 px is covered by the frame */

            /* every object stays inside the box (and clear of the frame) in imperial, as in metric */
            CHECK(m.right < sz->w - clear);
            CHECK(m.bottom < sz->h - clear);
            if (!(f.right < sz->w - clear) || !(f.bottom < sz->h - clear))
                printf("  %s %s imperial: ink reaches x=%d y=%d (box %dx%d, clear %d)\n", sz->name, r->name, f.right, f.bottom,
                       sz->w, sz->h, clear);
            CHECK(f.right < sz->w - clear);
            CHECK(f.bottom < sz->h - clear);

            /* no new contact: two objects that did not touch in metric do not touch in imperial (same order of creation) */
            CHECK(m.n == f.n);
            for (int i = 0; i < m.n && i < f.n; i++)
                for (int j = i + 1; j < f.n; j++)
                    if (overlap(&f.o[i], &f.o[j]) && !overlap(&m.o[i], &m.o[j]))
                    {
                        printf("  %s %s: \"%s\" and \"%s\" touch in imperial only\n", sz->name, r->name, f.o[i].text, f.o[j].text);
                        CHECK(0);
                    }
            if (sz->w - 1 - m.right < margin_m) margin_m = sz->w - 1 - m.right;
            if (sz->w - 1 - f.right < margin_f) margin_f = sz->w - 1 - f.right;
            pairs++;
        }
        printf("  %-10s least room to the right edge (px, the frame takes 4): metric %d, imperial %d\n", SIZES[si].name, margin_m, margin_f);
    }
    CHECK(pairs == (int)(N_SIZES * N_READINGS));
}

#ifndef BASELINE
/* The time format (API 0.9.0): in 24 h the corner is what it was (the render is compared with the widget of the commit before the
 * setting by run-indoor-climate.sh); in 12 h the time stays inside the box, clear of the title and of what 24 h did not touch, in both
 * units, at every size and for the widest times. The compact form ("7:33p") is chosen where "7:33 PM" does not fit between the
 * title and the right edge: the table says where. */
static void set_clock(int hour, int minute)
{
    g_time = (g_time - g_time % 86400) + hour * 3600 + minute * 60;
}

static const ink_t *find_time(const inks_t *r)
{
    for (int i = 0; i < r->n; i++)
        if (strchr(r->o[i].text, ':') != NULL)
            return &r->o[i];
    return NULL;
}

static void scenario_time_format(void)
{
    static const int TIMES[][2] = { {0, 0}, {10, 8}, {12, 0}, {19, 33}, {23, 59}, {9, 5}, {14, 5} };
    static const char *const UNITS[] = { "metric", "imperial" };
    int cases = 0;

    /* the texts */
    inks_t ink;
    time_format_set_current(TIME_FORMAT_24H);
    set_clock(14, 5);
    run_case(&READINGS[0], &SIZES[3], "metric", &ink, "f24");
    CHECK(find(&ink, "14:05") != NULL);
    time_format_set_current(TIME_FORMAT_12H);
    run_case(&READINGS[0], &SIZES[3], "metric", &ink, "f12");
    CHECK(find(&ink, "2:05\xC2\xA0" "PM") != NULL);                 /* M, 400 px: the full form */
    run_case(&READINGS[0], &SIZES[0], "metric", &ink, "f12");
    CHECK(find(&ink, "2:05p") != NULL);                             /* S, 200 px: the compact form */
    time_format_set_current(TIME_FORMAT_24H);
    CHECK(widget_indoor_climate_update_data() == ESP_OK);          /* the next update takes the new format, no new draw */
    measure(&ink);
    CHECK(find(&ink, "14:05") != NULL);
    time_format_set_current(TIME_FORMAT_12H);
    CHECK(widget_indoor_climate_update_data() == ESP_OK);
    measure(&ink);
    CHECK(find(&ink, "2:05p") != NULL);

    for (size_t si = 0; si < N_SIZES; si++)
    {
        int least_gap = 1 << 20;
        const char *form = "full";
        for (size_t ri = 0; ri < N_READINGS; ri++)
            for (int u = 0; u < 2; u++)
                for (size_t ti = 0; ti < sizeof TIMES / sizeof TIMES[0]; ti++)
                {
                    const size_t_ *sz = &SIZES[si];
                    const reading_t *r = &READINGS[ri];
                    inks_t a, b;
                    set_clock(TIMES[ti][0], TIMES[ti][1]);
                    time_format_set_current(TIME_FORMAT_24H);
                    run_case(r, sz, UNITS[u], &a, "g24");
                    time_format_set_current(TIME_FORMAT_12H);
                    run_case(r, sz, UNITS[u], &b, "g12");
                    bool frame = !(sz->w >= 480 && sz->h >= 320);
                    int clear = frame ? 8 : 0;
                    CHECK(b.right < sz->w - clear);
                    CHECK(b.bottom < sz->h - clear);
                    CHECK(a.n == b.n);
                    for (int i = 0; i < a.n && i < b.n; i++)
                        for (int j = i + 1; j < b.n; j++)
                            if (overlap(&b.o[i], &b.o[j]) && !overlap(&a.o[i], &a.o[j]))
                            {
                                printf("  %s %s %s %02d:%02d: \"%s\" and \"%s\" touch in 12 h only\n", sz->name, r->name, UNITS[u],
                                       TIMES[ti][0], TIMES[ti][1], b.o[i].text, b.o[j].text);
                                CHECK(0);
                            }
                    const ink_t *t = find_time(&b), *title = find(&b, "INDOOR");
                    CHECK(t != NULL && title != NULL);
                    if (t && title)
                    {
                        int gap = t->x0 - title->x1 - 1;
                        if (gap < least_gap)
                            least_gap = gap;
                        CHECK(gap >= 8);                    /* the title and the time are never glued */
                        if (strstr(t->text, "M") == NULL)
                            form = "compact";
                    }
                    cases++;
                }
        printf("  %-10s 12 h: %-7s form, least gap title-time %d px\n", SIZES[si].name, form, least_gap);
    }
    CHECK(cases == (int)(N_SIZES * N_READINGS * 2 * (sizeof TIMES / sizeof TIMES[0])));
    time_format_set_current(TIME_FORMAT_24H);
}
#endif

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

    scenario_texts();
    scenario_layout();
#ifndef BASELINE
    scenario_time_format();
#endif
    printf("indoor_climate widget: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
