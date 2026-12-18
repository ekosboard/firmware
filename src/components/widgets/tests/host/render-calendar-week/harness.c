/* Host test and render of the week view of the calendar widgets on the REAL LVGL 9.2.2 (the managed component of the tree) with
 * the real fonts: the real widget/google_calendar.c and widget/apple_calendar.c, the shared update cycle (calendar_events.c), the
 * reader (ical, caldav), the layout (calendar_week_layout.c) and the drawing (calendar_week.c), a scripted network in place of
 * https_get_limited() and a scripted clock (time() is wrapped). What it checks: the requests (the week window), the events that
 * reach the screen, the objects created, the states, what is left on the screen when an update fails, the log (never an
 * address, an account or a title), and how it looks on the board's display (800 x 480, I1, no antialiasing).
 *
 * Usage: harness [-o out-dir] [-d design-dir] [-g golden-file] [-u]
 *   -o   writes the box of each scenario as <name>.pbm (P4, 1 = black)
 *   -d   a directory of the design images as <name>.pbm: for each scenario that has one, prints how much of the ink is the same
 *   -g   golden file: "name hash min_permille" per scenario: the render must have that hash (any change of the drawing fails), and
 *        the ink shared with the design must not fall under min_permille
 *   -u   with -g: writes the golden file from this run instead of checking it
 * Exit status 0 = every check passed. The calendars and the account are SYNTHETIC. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "lvgl.h"
#include "widget.h"
#include "widget/google_calendar.h"
#include "widget/apple_calendar.h"
#include "calendar_events.h"
#include "calendar_feed.h"
#include "calendar_week.h"
#include "HTTPS_request.h"
#include "esp_heap_caps.h"
#include "ical.h"

#define W 800
#define H 480

static int g_checks, g_failed;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_STR(a, b) do { const char *x_ = (a), *y_ = (b); g_checks++; if (strcmp(x_, y_) != 0) { g_failed++; \
    printf("FAIL %s:%d: %s is \"%s\", wanted \"%s\"\n", __FILE__, __LINE__, #a, x_, y_); } } while (0)

/* ------------------------------------------------------------------ the platform */

static char g_log[1 << 16];
static size_t g_log_used;
void harness_log(const char *level, const char *tag, const char *fmt, ...)
{
    va_list ap;
    if (g_log_used + 600 >= sizeof(g_log))
        return;
    g_log_used += (size_t)snprintf(g_log + g_log_used, 64, "%s (%s) ", level, tag);
    va_start(ap, fmt);
    g_log_used += (size_t)vsnprintf(g_log + g_log_used, 500, fmt, ap);
    va_end(ap);
    g_log[g_log_used++] = '\n';
    g_log[g_log_used] = '\0';
}
static void log_reset(void) { g_log_used = 0; g_log[0] = '\0'; }

const char *esp_err_to_name(esp_err_t e) { (void)e; return "ERR"; }
size_t harness_free_internal = 120000;
size_t harness_free_psram = 8000000;

static time_t g_now;
time_t __wrap_time(time_t *t)
{
    if (t != NULL)
        *t = g_now;
    return g_now;
}
static bool g_synced = true;
bool widget_schedule_time_is_synced(void) { return g_synced; }

static widget_t g_widget = { .type = WIDGET_TYPE_GOOGLE_CALENDAR, .pos_x = 0, .pos_y = 0, .width = 704, .height = 464 };
esp_err_t get_widget_by_type(const widget_type_t type, widget_t **w)
{
    if (type != WIDGET_TYPE_GOOGLE_CALENDAR)
        return ESP_FAIL;
    *w = &g_widget;
    return ESP_OK;
}

/* ------------------------------------------------------------------ the network: one scripted answer */

static const char *g_body;                  /* the answer of the feed, NULL: none */
static esp_err_t g_net_err;                 /* what the call returns */
static int g_net_status = 200;
static int g_net_calls;
static char g_net_url[300];

esp_err_t https_get_limited(const char *url, size_t max_len, char **out, int *status, int *len)
{
    (void)max_len;
    g_net_calls++;
    snprintf(g_net_url, sizeof(g_net_url), "%s", url);
    *out = NULL;
    *status = -1;
    *len = 0;
    if (g_net_err != ESP_OK)
        return g_net_err;
    *status = g_net_status;
    if (g_body != NULL)
    {
        const size_t n = strlen(g_body);
        *out = malloc(n + 1);
        memcpy(*out, g_body, n + 1);
        *len = (int)n;
    }
    return ESP_OK;
}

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

static const char *g_out, *g_design, *g_golden;
static bool g_update_golden;
static FILE *g_golden_new;

static uint64_t hash_box(int w, int h)
{
    uint64_t hv = 1469598103934665603ull;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            hv ^= (uint64_t)pixel_black(x, y) + 1u;
            hv *= 1099511628211ull;
        }
    return hv;
}

static int ink_count(int w, int h)
{
    int n = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            n += pixel_black(x, y);
    return n;
}

static void write_box(const char *name, int w, int h)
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
    fprintf(f, "P4\n%d %d\n", w, h);
    for (int y = 0; y < h; y++)
        for (int bx = 0; bx < (w + 7) / 8; bx++)
        {
            int b = 0;
            for (int i = 0; i < 8; i++)
                b = (b << 1) | ((bx * 8 + i < w) ? pixel_black(bx * 8 + i, y) : 0);
            fputc(b, f);
        }
    fclose(f);
}

/* The design image of a scenario: a P4 file of the box (1 = black). Returns the share of the ink that is the same, in
 * thousandths of the union of the two inks (-1: no design image), and the number of pixels that differ. */
static int compare_design(const char *name, int w, int h, int *different, int *ink_design, int *ink_render)
{
    *different = 0;
    if (g_design == NULL)
        return -1;
    char path[400];
    snprintf(path, sizeof path, "%s/%s.pbm", g_design, name);
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    int dw = 0, dh = 0;
    if (fscanf(f, "P4 %d %d", &dw, &dh) != 2 || dw != w || dh != h)
    {
        fclose(f);
        printf("FAIL the design image of %s is %dx%d, the box %dx%d\n", name, dw, dh, w, h);
        g_failed++;
        return -1;
    }
    fgetc(f);
    const int stride = (w + 7) / 8;
    uint8_t *bits = malloc((size_t)stride * (size_t)h);
    const size_t got = fread(bits, 1, (size_t)stride * (size_t)h, f);
    fclose(f);
    CHECK(got == (size_t)stride * (size_t)h);
    int common = 0, d = 0, r = 0, diff = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            const int a = (bits[y * stride + x / 8] >> (7 - x % 8)) & 1;
            const int b = pixel_black(x, y);
            d += a;
            r += b;
            common += a && b;
            diff += a != b;
        }
    free(bits);
    *different = diff;
    *ink_design = d;
    *ink_render = r;
    const int uni = d + r - common;
    return uni == 0 ? 1000 : (int)((common * 1000LL) / uni);
}

static char g_golden_text[1 << 14];
static void load_golden(void)
{
    if (g_golden == NULL || g_update_golden)
        return;
    FILE *f = fopen(g_golden, "r");
    if (!f)
    {
        printf("FAIL the golden file %s cannot be read\n", g_golden);
        g_failed++;
        g_golden = NULL;
        return;
    }
    const size_t n = fread(g_golden_text, 1, sizeof(g_golden_text) - 1, f);
    g_golden_text[n] = '\0';
    fclose(f);
}

/* Called after the box is on the display: the render of `name` is written, compared with the design, with the golden. */
static calendar_events_t *child(void);

static void judge(const char *name, int w, int h)
{
    write_box(name, w, h);
    int diff = 0, dink = 0, rink = 0;
    const int permille = compare_design(name, w, h, &diff, &dink, &rink);
    const uint64_t hv = hash_box(w, h);
    if (getenv("WEEK_MEM") != NULL && child() != NULL && child()->content != NULL)
    {
        lv_mem_monitor_t mon;
        lv_mem_monitor(&mon);
        printf("  %-30s objects %3d, LVGL pool used %6u bytes (64-bit host: an upper bound), peak %6u\n", name,
                (int)lv_obj_get_child_count(child()->content), (unsigned)(mon.total_size - mon.free_size), (unsigned)mon.max_used);
    }
    if (permille >= 0)
        printf("  %-30s ink design %5d render %5d: %6.1f%% of the ink is the same, %d pixels differ\n", name, dink, rink,
                permille / 10.0, diff);
    else
        printf("  %-30s ink render %5d (no design image)\n", name, ink_count(w, h));
    if (g_golden == NULL)
        return;
    if (g_update_golden)
    {
        if (g_golden_new != NULL)
            fprintf(g_golden_new, "%s %016llx %d\n", name, (unsigned long long)hv, permille < 0 ? 0 : permille);
        return;
    }
    char key[100];
    snprintf(key, sizeof key, "\n%s ", name);
    const char *line = strstr(g_golden_text, key);
    if (line == NULL && strncmp(g_golden_text, key + 1, strlen(key) - 1) == 0)
        line = g_golden_text - 1;
    g_checks++;
    if (line == NULL)
    {
        g_failed++;
        printf("FAIL %s is not in the golden file\n", name);
        return;
    }
    unsigned long long want = 0;
    int minp = 0;
    if (sscanf(line + strlen(key), "%llx %d", &want, &minp) != 2)
    {
        g_failed++;
        printf("FAIL the golden line of %s cannot be read\n", name);
        return;
    }
    g_checks++;
    if (want != (unsigned long long)hv)
    {
        g_failed++;
        printf("FAIL the drawing of %s changed (hash %016llx, golden %016llx)\n", name, (unsigned long long)hv, want);
    }
    g_checks++;
    if (permille >= 0 && permille < minp)
    {
        g_failed++;
        printf("FAIL %s shares %.1f%% of the ink with the design, it was %.1f%%\n", name, permille / 10.0, minp / 10.0);
    }
}

/* ------------------------------------------------------------------ the calendars: iCalendar text from events */

#define TZ_BRUSSELS "CET-1CEST,M3.5.0,M10.5.0/3"

/* an event as the mockups say it: local date and time, length in minutes; days > 0: an all-day event of that many days */
typedef struct { int y, mo, d, h, mi, len, days; const char *title; } ev_t;

static int64_t at(int y, int mo, int d, int h, int mi)
{
    struct tm t = { .tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_hour = h, .tm_min = mi, .tm_isdst = -1 };
    return (int64_t)mktime(&t);
}
static int64_t ev_s(const ev_t *e) { return at(e->y, e->mo, e->d, e->h, e->mi); }
static int64_t ev_e(const ev_t *e) { return e->days > 0 ? at(e->y, e->mo, e->d + e->days, 0, 0) : ev_s(e) + (int64_t)e->len * 60; }

static char g_ics[96 * 1024];

static void ics_build(const ev_t *ev, int n)
{
    size_t u = (size_t)snprintf(g_ics, sizeof g_ics, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//synthetic//EN\r\n");
    for (int i = 0; i < n; i++)
    {
        u += (size_t)snprintf(g_ics + u, sizeof g_ics - u, "BEGIN:VEVENT\r\nUID:ev%d@synthetic.test\r\nSUMMARY:%s\r\n", i, ev[i].title);
        char a[32], b[32];
        if (ev[i].days > 0)
        {
            time_t s = (time_t)ev_s(&ev[i]), e = (time_t)ev_e(&ev[i]);
            struct tm ts, te;
            localtime_r(&s, &ts);
            localtime_r(&e, &te);
            strftime(a, sizeof a, "%Y%m%d", &ts);
            strftime(b, sizeof b, "%Y%m%d", &te);
            u += (size_t)snprintf(g_ics + u, sizeof g_ics - u, "DTSTART;VALUE=DATE:%s\r\nDTEND;VALUE=DATE:%s\r\n", a, b);
        }
        else
        {
            time_t s = (time_t)ev_s(&ev[i]), e = (time_t)ev_e(&ev[i]);
            struct tm ts, te;
            gmtime_r(&s, &ts);
            gmtime_r(&e, &te);
            strftime(a, sizeof a, "%Y%m%dT%H%M%SZ", &ts);
            strftime(b, sizeof b, "%Y%m%dT%H%M%SZ", &te);
            u += (size_t)snprintf(g_ics + u, sizeof g_ics - u, "DTSTART:%s\r\nDTEND:%s\r\n", a, b);
        }
        u += (size_t)snprintf(g_ics + u, sizeof g_ics - u, "END:VEVENT\r\n");
    }
    snprintf(g_ics + u, sizeof g_ics - u, "END:VCALENDAR\r\n");
}

#define T(d, h, m, len, title) { 2026, 12, d, h, m, len, 0, title }
#define TN(d, h, m, len, title) { 2026, 11, d, h, m, len, 0, title }
#define ALLDAY(d, days, title) { 2026, 12, d, 0, 0, 0, days, title }

/* the typical week of the mockups: Monday 30 November to Sunday 6 December 2026, today Thursday 3 */
static const ev_t TYPICAL[] = {
    TN(30, 8, 30, 45, "School run"), TN(30, 18, 30, 60, "Gym"),
    T(2, 14, 0, 30, "Call with Paul"),
    T(3, 9, 30, 90, "Team meeting"), T(3, 12, 30, 60, "Lunch with Marie and Paul"), T(3, 18, 0, 60, "Piano lesson"),
    T(4, 14, 0, 45, "Dentist"), T(4, 19, 30, 120, "Dinner at Paul and Marie"),
    T(5, 10, 0, 120, "Market"), T(5, 15, 0, 90, "Football match"),
    T(6, 11, 0, 90, "Family brunch"),
    ALLDAY(2, 3, "Conference in Lyon"), ALLDAY(4, 1, "Marie's birthday"),
};
#define N_TYPICAL ((int)(sizeof TYPICAL / sizeof TYPICAL[0]))

/* the busy week: nine on Thursday */
static const ev_t BUSY[] = {
    TN(30, 8, 30, 45, "School run"), TN(30, 9, 30, 30, "Standup"), TN(30, 12, 0, 60, "Lunch with Ana"), TN(30, 18, 30, 60, "Gym"),
    T(1, 9, 0, 30, "Dentist"), T(1, 14, 0, 60, "Workshop"), T(1, 18, 0, 60, "Piano lesson"),
    T(2, 8, 30, 45, "School run"), T(2, 14, 0, 30, "Call with Paul"),
    T(3, 7, 45, 30, "Bus to Lyon"), T(3, 9, 0, 30, "Standup"), T(3, 9, 30, 60, "Team meeting"), T(3, 11, 0, 60, "Design review"),
    T(3, 12, 30, 60, "Lunch with Marie"), T(3, 14, 0, 30, "Budget call"), T(3, 16, 0, 30, "Retro"), T(3, 18, 0, 60, "Piano lesson"),
    T(3, 19, 30, 60, "Gym"),
    T(4, 14, 0, 45, "Dentist"), T(4, 19, 30, 120, "Dinner at Paul and Marie"),
    ALLDAY(2, 3, "Conference in Lyon"), ALLDAY(4, 1, "Marie's birthday"),
};
#define N_BUSY ((int)(sizeof BUSY / sizeof BUSY[0]))

/* ------------------------------------------------------------------ scenarios */

static lv_obj_t *g_screen;

typedef struct { const char *key; const char *value; } kv_t;

static void set_config(const kv_t *kv)
{
    widget_config_list_free(g_widget.config);
    g_widget.config = NULL;
    for (; kv && kv->key; kv++)
        g_widget.config = widget_config_list_create_node(g_widget.config, kv->key, kv->value);
}

static calendar_events_t *child(void) { return (calendar_events_t *)g_widget.child; }

static void new_scenario(int w, int h, time_t now, const kv_t *kv)
{
    if (g_widget.lv_obj != NULL)
        widget_google_calendar_erase();
    g_widget.width = (uint16_t)w;
    g_widget.height = (uint16_t)h;
    g_now = now;
    g_synced = true;
    g_net_err = ESP_OK;
    g_net_status = 200;
    g_net_calls = 0;
    g_body = NULL;
    set_config(kv);
    log_reset();
}

#define URL "https://cal.example.test/private-4f9a/basic.ics"
#define KV_WEEK { "ics_url", URL }, { "view", "week" }, { "days_ahead", "7" }, { "max_events", "16" }
static const kv_t KV_W[] = { KV_WEEK, { NULL, NULL } };
static const kv_t KV_LIST[] = { { "ics_url", URL }, { "view", "list" }, { "days_ahead", "7" }, { "max_events", "16" }, { NULL, NULL } };

static void no_secret_in_log(const char *what)
{
    g_checks++;
    if (strstr(g_log, "cal.example") || strstr(g_log, "private-4f9a") || strstr(g_log, "Conference") || strstr(g_log, "School run") ||
            strstr(g_log, "Dentist") || strstr(g_log, "Team meeting"))
    {
        g_failed++;
        printf("FAIL the log of \"%s\" holds an address or a title:\n%s\n", what, g_log);
    }
}

/* one scenario: draw, update with `body`, judge */
static esp_err_t run_week(const char *name, int w, int h, time_t now, const ev_t *ev, int n)
{
    new_scenario(w, h, now, KV_W);
    ics_build(ev, n);
    g_body = g_ics;
    CHECK(widget_google_calendar_draw(g_screen) == ESP_OK);
    settle();
    const esp_err_t r = widget_google_calendar_update_data();
    settle();
    judge(name, w, h);
    no_secret_in_log(name);
    return r;
}

static int count_children(lv_obj_t *o) { return (int)lv_obj_get_child_count(o); }

static void scenario_typical(void)
{
    const time_t now = (time_t)at(2026, 12, 3, 10, 0);
    CHECK(run_week("calendar_week_l", 704, 464, now, TYPICAL, N_TYPICAL) == ESP_OK);
    calendar_events_t *c = child();
    CHECK(c != NULL && c->count == N_TYPICAL && c->in_window == N_TYPICAL && c->frame == CAL_VIEW_WEEK_L);
    CHECK(g_net_calls == 1);
    /* the objects: separators 6, rules 2, today 1, bars 2 x 2, headers 7 x 2 + 2 months (Mon and Tue 1 Dec), 11 blocks x 2, 1 frame */
    CHECK(count_children(c->content) == 6 + 2 + 1 + 4 + 14 + 2 + 22 + 1);
    CHECK(run_week("calendar_week_m", 480, 320, now, TYPICAL, N_TYPICAL) == ESP_OK);
    CHECK(child()->frame == CAL_VIEW_WEEK_M);
}

static void scenario_busy(void)
{
    const time_t now = (time_t)at(2026, 12, 3, 12, 45);
    CHECK(run_week("calendar_week_l_busy", 704, 464, now, BUSY, N_BUSY) == ESP_OK);
    CHECK(run_week("calendar_week_m_busy", 480, 320, now, BUSY, N_BUSY) == ESP_OK);
}

static void scenario_empty(void)
{
    const time_t now = (time_t)at(2026, 12, 3, 10, 0);
    CHECK(run_week("calendar_week_l_empty", 704, 464, now, NULL, 0) == ESP_OK);
    CHECK(run_week("calendar_week_m_empty", 480, 320, now, NULL, 0) == ESP_OK);
    /* an event of next week only: the window is this week, so the week is empty */
    const ev_t next[] = { T(8, 9, 0, 60, "Next week") };
    CHECK(run_week("empty_next_week", 704, 464, now, next, 1) == ESP_OK);
    CHECK(child()->count == 0);
}

/* the cap of the reader, as the mockup draws it: 16 events read of 23 (the widget's own cap is 32: see scenario_cap32) */
static void capped_get(const void *ctx, int i, cal_week_event_t *out)
{
    const ev_t *e = ctx;
    out->start = ev_s(&e[i]);
    out->end = ev_e(&e[i]);
    out->all_day = e[i].days > 0;
    out->summary = e[i].title;
}

static void scenario_capped_mockup(void)
{
    static const ev_t cap16[] = {
        TN(30, 8, 30, 45, "School run"), TN(30, 9, 30, 30, "Standup"), TN(30, 12, 0, 60, "Lunch with Ana"), TN(30, 18, 30, 60, "Gym"),
        T(1, 9, 0, 30, "Dentist"), T(1, 10, 30, 60, "Workshop"), T(1, 14, 0, 60, "Call with Paul"), T(1, 18, 0, 60, "Piano lesson"),
        T(2, 8, 30, 45, "School run"), T(2, 10, 0, 60, "Team meeting"), T(2, 12, 30, 60, "Lunch with Marie"), T(2, 16, 0, 30, "Retro"),
        T(3, 9, 0, 30, "Standup"), T(3, 11, 0, 60, "Design review"), T(3, 14, 0, 30, "Budget call"), T(3, 18, 0, 60, "Piano lesson"),
    };
    new_scenario(704, 464, (time_t)at(2026, 12, 2, 10, 20), KV_W);
    CHECK(widget_google_calendar_draw(g_screen) == ESP_OK);
    calendar_events_t *c = child();
    cal_week_draw_stats_t st;
    calendar_week_draw(c->content, 704, 464, (time_t)at(2026, 12, 2, 10, 20), 16, capped_get, cap16, 23, &st);
    settle();
    judge("calendar_week_l_capped", 704, 464);
    CHECK(st.layout.capped_col == 3 && st.layout.more[3] == 7 && st.layout.placed[3] == 4);
}

static void scenario_states(void)
{
    const time_t now = (time_t)at(2026, 12, 3, 10, 0);
    const int sizes[2][2] = { { 704, 464 }, { 480, 320 } };
    const char *tag[2] = { "l", "m" };
    for (int k = 0; k < 2; k++)
    {
        const int w = sizes[k][0], h = sizes[k][1];
        char name[64];

        /* before the first answer */
        new_scenario(w, h, now, KV_W);
        CHECK(widget_google_calendar_draw(g_screen) == ESP_OK);
        settle();
        snprintf(name, sizeof name, "calendar_week_%s_nodata", tag[k]);
        judge(name, w, h);

        /* nothing to fetch: said at once at the draw */
        static const kv_t none[] = { { "ics_url", "" }, { "view", "week" }, { NULL, NULL } };
        new_scenario(w, h, now, none);
        CHECK(widget_google_calendar_draw(g_screen) == ESP_OK);
        settle();
        snprintf(name, sizeof name, "calendar_week_%s_nocal", tag[k]);
        judge(name, w, h);
        CHECK(widget_google_calendar_update_data() == ESP_OK && g_net_calls == 0);

        /* an address that is not one */
        static const kv_t bad[] = { { "ics_url", "ftp://cal.example.test/x" }, { "view", "week" }, { NULL, NULL } };
        new_scenario(w, h, now, bad);
        CHECK(widget_google_calendar_draw(g_screen) == ESP_OK);
        CHECK(widget_google_calendar_update_data() == ESP_FAIL && g_net_calls == 0);
        settle();
        snprintf(name, sizeof name, "calendar_week_%s_badurl", tag[k]);
        judge(name, w, h);

        /* the server cannot be reached */
        new_scenario(w, h, now, KV_W);
        g_net_err = ESP_FAIL;
        CHECK(widget_google_calendar_draw(g_screen) == ESP_OK);
        CHECK(widget_google_calendar_update_data() == ESP_FAIL);
        settle();
        snprintf(name, sizeof name, "calendar_week_%s_unavailable", tag[k]);
        judge(name, w, h);

        /* too big */
        new_scenario(w, h, now, KV_W);
        g_net_err = ESP_ERR_INVALID_SIZE;
        CHECK(widget_google_calendar_draw(g_screen) == ESP_OK);
        CHECK(widget_google_calendar_update_data() == ESP_FAIL);
        settle();
        snprintf(name, sizeof name, "calendar_week_%s_toobig", tag[k]);
        judge(name, w, h);

        /* not a calendar */
        new_scenario(w, h, now, KV_W);
        g_body = "<html><body>Sign in</body></html>";
        CHECK(widget_google_calendar_draw(g_screen) == ESP_OK);
        CHECK(widget_google_calendar_update_data() == ESP_FAIL);
        settle();
        snprintf(name, sizeof name, "calendar_week_%s_notical", tag[k]);
        judge(name, w, h);

        /* the clock is not set */
        new_scenario(w, h, now, KV_W);
        g_synced = false;
        CHECK(widget_google_calendar_draw(g_screen) == ESP_OK);
        CHECK(widget_google_calendar_update_data() == ESP_FAIL && g_net_calls == 0);
        settle();
        snprintf(name, sizeof name, "calendar_week_%s_notime", tag[k]);
        judge(name, w, h);
        no_secret_in_log(name);
    }
}

/* the last grid stays when an update fails; a week with nothing left of it says the state */
static void scenario_failure_keeps_grid(void)
{
    const time_t now = (time_t)at(2026, 12, 3, 10, 0);
    CHECK(run_week("keep_1_ok", 704, 464, now, TYPICAL, N_TYPICAL) == ESP_OK);
    const int objects_before = count_children(child()->content);
    g_net_err = ESP_FAIL;
    CHECK(widget_google_calendar_update_data() == ESP_FAIL);
    settle();
    judge("keep_2_after_failure", 704, 464);
    CHECK(child()->message == NULL && count_children(child()->content) == objects_before);   /* the same grid, the finished events too */
    /* the next Monday: nothing of the stored events is on that week any more: the state is shown */
    g_now = (time_t)at(2026, 12, 8, 10, 0);
    CHECK(widget_google_calendar_update_data() == ESP_FAIL);
    settle();
    CHECK(child()->message != NULL && strcmp(child()->message, "Calendar unavailable") == 0 && count_children(child()->content) == 1);
    judge("keep_3_next_week", 704, 464);
}

/* the view follows the setting and the size: week -> list -> week, a box that is too small keeps the list */
static void scenario_view_switch(void)
{
    const time_t now = (time_t)at(2026, 12, 3, 10, 0);
    CHECK(run_week("switch_1_week", 704, 464, now, TYPICAL, N_TYPICAL) == ESP_OK);
    calendar_events_t *c = child();
    CHECK(c->frame == CAL_VIEW_WEEK_L);

    set_config(KV_LIST);                                   /* the user chose the list: update() redraws what is in memory */
    CHECK(widget_google_calendar_update() == ESP_OK);
    settle();
    CHECK(c->frame == CAL_VIEW_LIST);
    judge("switch_2_list_again", 704, 464);

    set_config(KV_W);
    g_widget.width = 320;                                  /* too small for the week: the list, whatever the setting says */
    g_widget.height = 200;
    CHECK(widget_google_calendar_update() == ESP_OK);
    settle();
    CHECK(c->frame == CAL_VIEW_LIST);

    g_widget.width = 480;
    g_widget.height = 320;
    CHECK(widget_google_calendar_update() == ESP_OK);
    settle();
    CHECK(c->frame == CAL_VIEW_WEEK_M);
    judge("switch_3_week_m", 480, 320);

    static const kv_t odd[] = { { "ics_url", URL }, { "view", "Week" }, { NULL, NULL } };     /* an unknown value is the list */
    set_config(odd);
    CHECK(widget_google_calendar_update() == ESP_OK);
    CHECK(c->frame == CAL_VIEW_LIST);
    static const kv_t nokey[] = { { "ics_url", URL }, { NULL, NULL } };                       /* a card from before the setting */
    set_config(nokey);
    g_widget.width = 704;
    g_widget.height = 464;
    CHECK(widget_google_calendar_update() == ESP_OK);
    CHECK(c->frame == CAL_VIEW_LIST);
}

/* the list is what it was: the same events, view = list, on the same box, draw and compare with a list drawn by a widget that
 * knows no setting (no key): the same objects */
static void scenario_list_unchanged(void)
{
    const time_t now = (time_t)at(2026, 12, 3, 10, 0);
    ics_build(TYPICAL, N_TYPICAL);
    static const kv_t nokey[] = { { "ics_url", URL }, { "days_ahead", "7" }, { "max_events", "16" }, { NULL, NULL } };
    new_scenario(704, 464, now, nokey);
    g_body = g_ics;
    CHECK(widget_google_calendar_draw(g_screen) == ESP_OK);
    CHECK(widget_google_calendar_update_data() == ESP_OK);
    settle();
    const uint64_t h_nokey = hash_box(704, 464);
    const int n_nokey = count_children(child()->content);
    write_box("list_nokey", 704, 464);

    new_scenario(704, 464, now, KV_LIST);
    ics_build(TYPICAL, N_TYPICAL);
    g_body = g_ics;
    CHECK(widget_google_calendar_draw(g_screen) == ESP_OK);
    CHECK(widget_google_calendar_update_data() == ESP_OK);
    settle();
    CHECK(hash_box(704, 464) == h_nokey && count_children(child()->content) == n_nokey);
    judge("list_view_list", 704, 464);

    /* week, then list again by the settings: the same picture as the list that never was a week */
    new_scenario(704, 464, now, KV_W);
    ics_build(TYPICAL, N_TYPICAL);
    g_body = g_ics;
    CHECK(widget_google_calendar_draw(g_screen) == ESP_OK);
    CHECK(widget_google_calendar_update_data() == ESP_OK);
    settle();
    CHECK(hash_box(704, 464) != h_nokey);
    set_config(KV_LIST);
    CHECK(widget_google_calendar_update() == ESP_OK);
    settle();
    /* no network: the list shows what the week had read, without the events already over */
    CHECK(child()->count > 0);
    /* the next update reads the list window again: the same list as the one that never was a week */
    CHECK(widget_google_calendar_update_data() == ESP_OK);
    settle();
    write_box("list_after_week", 704, 464);
    CHECK(hash_box(704, 464) == h_nokey);
    CHECK(count_children(child()->content) == n_nokey);
}

/* the request window of the week: [Monday 00:00, next Monday 00:00), the events of the days already over are on the grid */
static void scenario_window(void)
{
    /* an event on Monday morning, now is Friday: it is on the grid; the list would not have it */
    static const ev_t early[] = { TN(30, 8, 30, 45, "Early") };
    CHECK(run_week("window_week", 704, 464, (time_t)at(2026, 12, 4, 15, 0), early, 1) == ESP_OK);
    CHECK(child()->count == 1);
    new_scenario(704, 464, (time_t)at(2026, 12, 4, 15, 0), KV_LIST);
    ics_build(early, 1);
    g_body = g_ics;
    CHECK(widget_google_calendar_draw(g_screen) == ESP_OK);
    CHECK(widget_google_calendar_update_data() == ESP_OK);
    CHECK(child()->count == 0);                             /* the list reads [now, now + 7 days): Monday is over */

    /* an event of Sunday 23:30 and one of Monday 00:00 next week: only the first is read */
    static const ev_t edge[] = { T(6, 23, 30, 20, "Late"), T(7, 0, 0, 20, "Next week") };
    CHECK(run_week("window_edge", 704, 464, (time_t)at(2026, 12, 4, 15, 0), edge, 2) == ESP_OK);
    CHECK(child()->count == 1 && strcmp(child()->events[0].summary, "Late") == 0);

    /* the week of the change of hour: the window is 7 days and 1 h, and the Sunday of 25 hours keeps its events */
    const ev_t autumn[] = {
        { 2026, 10, 25, 23, 30, 20, 0, "Sunday night" }, { 2026, 10, 26, 0, 10, 20, 0, "Monday after" }, { 2026, 10, 19, 8, 0, 20, 0, "Monday" },
    };
    CHECK(run_week("window_dst_autumn", 704, 464, (time_t)at(2026, 10, 22, 12, 0), autumn, 3) == ESP_OK);
    CHECK(child()->count == 2);                             /* Monday 19 and Sunday 25 at 23:30; Monday 26 00:10 is the next week */
    const ev_t spring[] = {
        { 2026, 3, 29, 3, 30, 20, 0, "After the jump" }, { 2026, 3, 30, 0, 10, 20, 0, "Monday after" }, { 2026, 3, 23, 8, 0, 20, 0, "Monday" },
    };
    CHECK(run_week("window_dst_spring", 704, 464, (time_t)at(2026, 3, 26, 12, 0), spring, 3) == ESP_OK);
    CHECK(child()->count == 2);
}


/* The days of the week that are over: on a Wednesday, what happened on Monday, on Tuesday and on Wednesday morning is on the grid, in
 * its own column, and a trip through the list does not lose it (the list skips what is over without touching the events in memory). */
static void scenario_past_days(void)
{
    static const ev_t week[] = {
        TN(30, 9, 0, 60, "Monday meeting"), T(1, 14, 0, 60, "Tuesday call"), T(2, 8, 0, 60, "Wednesday morning, over"),
        T(2, 15, 0, 60, "Wednesday afternoon"), T(3, 10, 0, 30, "Thursday"), T(6, 11, 0, 30, "Sunday"),
    };
    const time_t now = (time_t)at(2026, 12, 2, 10, 0);
    CHECK(run_week("past_days", 704, 464, now, week, 6) == ESP_OK);
    CHECK(child()->count == 6 && child()->in_window == 6 && child()->for_week);
    CHECK(strstr(g_log, "per day (shown/events): 1/1 1/1 2/2 1/1 0/0 0/0 1/1; bars 0 (+0 with no room), 0 outside the week") != NULL);
    const uint64_t h_week = hash_box(704, 464);

    /* the list: only what is not over, and the events in memory stay as they are */
    g_widget.update_data_timestamp = 12345;
    set_config(KV_LIST);
    CHECK(widget_google_calendar_update() == ESP_OK);
    settle();
    CHECK(child()->count == 6 && child()->events[0].start < (int64_t)at(2026, 12, 1, 0, 0));
    CHECK(g_widget.update_data_timestamp == 0);             /* a new reading is asked for: the list reads from now */

    /* and the week again, with no reading in between: the same picture, the days that are over included, no cap */
    g_widget.update_data_timestamp = 12345;
    set_config(KV_W);
    CHECK(widget_google_calendar_update() == ESP_OK);
    settle();
    write_box("past_days_again", 704, 464);
    CHECK(hash_box(704, 464) == h_week);
    CHECK(strstr(g_log, "the reader stopped at its cap") == NULL);

    /* data read for the list, then the week: no false cap (the list read 3 of the 5 events of its window, which is not a cut) */
    new_scenario(704, 464, now, KV_LIST);
    ics_build(week, 6);
    g_body = g_ics;
    CHECK(widget_google_calendar_draw(g_screen) == ESP_OK);
    CHECK(widget_google_calendar_update_data() == ESP_OK);
    settle();
    CHECK(!child()->for_week && child()->count == 3);       /* Wednesday afternoon, Thursday, Sunday */
}

/* The cap cuts the end of the week, never the days that are over: 40 events, the feed in the order of the last first */
static void scenario_cap_keeps_past(void)
{
    ev_t many[40];
    static char titles[40][32];
    for (int k = 0; k < 40; k++)
    {
        snprintf(titles[k], sizeof titles[k], "Event number %d", k + 1);
        /* the last first: event 1 is on Sunday evening, event 40 on Monday morning */
        const int j = 39 - k;                                        /* j: 0 is the first of the week */
        const int day = j / 6;                                       /* 6 a day from Monday 30 November */
        many[k] = (ev_t){ 2026, day == 0 ? 11 : 12, day == 0 ? 30 : day, 7 + j % 6, 0, 30, 0, titles[k] };
    }
    CHECK(run_week("cap_keeps_past", 704, 464, (time_t)at(2026, 12, 3, 10, 0), many, 40) == ESP_OK);
    calendar_events_t *c = child();
    CHECK(c->count == CAL_FEED_MAX_EVENTS && c->in_window == 40);
    CHECK(c->events[0].start == (int64_t)at(2026, 11, 30, 7, 0));    /* Monday morning is there */
    for (int i = 1; i < c->count; i++)
        CHECK(c->events[i].start >= c->events[i - 1].start);
    /* 6 a day: Monday to Friday is 30 events, Saturday has 2 of 6 and the last ones (Saturday evening, Sunday) were cut */
    CHECK(c->events[c->count - 1].start == (int64_t)at(2026, 12, 5, 8, 0));
    CHECK(strstr(g_log, "per day (shown/events): ") != NULL && strstr(g_log, "the reader stopped at its cap") != NULL);
}

/* the cap of the widget (32): more events in the week than it keeps */
static void scenario_cap32(void)
{
    ev_t many[40];
    static char titles[40][32];
    for (int k = 0; k < 40; k++)
    {
        snprintf(titles[k], sizeof titles[k], "Event number %d", k + 1);
        many[k] = (ev_t){ 2026, 12, 1 + k / 8, 7 + k % 8, 0, 30, 0, titles[k] };      /* 8 a day from Tuesday 1 December */
    }
    CHECK(run_week("cap32", 704, 464, (time_t)at(2026, 12, 3, 10, 0), many, 40) == ESP_OK);
    calendar_events_t *c = child();
    CHECK(c->count == CAL_FEED_MAX_EVENTS && c->in_window == 40);
    CHECK(strstr(g_log, "40 on in the week, 32 kept") != NULL);
    /* 32 events at 8 a day: Tuesday to Friday are complete, Saturday and Sunday were not read: hatched, and "+8" on Friday */
    CHECK(strstr(g_log, "the reader stopped at its cap") != NULL);
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) g_out = argv[++i];
        else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc) g_design = argv[++i];
        else if (strcmp(argv[i], "-g") == 0 && i + 1 < argc) g_golden = argv[++i];
        else if (strcmp(argv[i], "-u") == 0) g_update_golden = true;
    }
    setenv("TZ", TZ_BRUSSELS, 1);
    tzset();
    load_golden();
    if (g_golden != NULL && g_update_golden)
        g_golden_new = fopen(g_golden, "w");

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

    scenario_past_days();
    scenario_cap_keeps_past();
    scenario_typical();
    scenario_busy();
    scenario_empty();
    scenario_capped_mockup();
    scenario_states();
    scenario_failure_keeps_grid();
    scenario_view_switch();
    scenario_list_unchanged();
    scenario_window();
    scenario_cap32();

    if (g_golden_new != NULL)
        fclose(g_golden_new);
    printf("calendar week: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
