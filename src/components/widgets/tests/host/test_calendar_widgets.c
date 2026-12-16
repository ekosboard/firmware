/* Host test of the two calendar widgets as they are on the board: widget/google_calendar.c and widget/apple_calendar.c, the
 * shared update cycle (calendar_events.c), the reader (ical), the CalDAV answer (caldav), the drawing (calendar_view.c)
 * against a recording stub of LVGL and a stub of the network. The point: the same calendar, fetched as a feed by one and from a
 * CalDAV account by the other, gives the very same LVGL calls, and the two widgets end up in the same state in the same
 * situations. Built by run-widgets.sh under ASan and UBSan. Exit status 0 = every check passed.
 * The calendars are SYNTHETIC; the account is made up. */
#include "widget.h"
#include "widget/apple_calendar.h"
#include "widget/google_calendar.h"
#include "calendar_feed.h"
#include "HTTPS_request.h"
#include "widget_schedule.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "ics_to_caldav.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int g_checks, g_failed;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_EQ(a, b) do { long long x_ = (long long)(a), y_ = (long long)(b); g_checks++; if (x_ != y_) { g_failed++; \
    printf("FAIL %s:%d: %s == %s (%lld vs %lld)\n", __FILE__, __LINE__, #a, #b, x_, y_); } } while (0)

#define PARIS "CET-1CEST,M3.5.0,M10.5.0/3"
#define USER_NAME "me@icloud.com"
#define PASSWORD  "abcd-efgh-ijkl-mnop"
#define SECRET_URL_PART "s3cr3t-t0ken-0001"

/* ------------------------------------------------------------------ the platform, as the test says it is */

static const char *g_ical_dir;
static time_t g_now;
time_t time(time_t *t) { if (t) *t = g_now; return g_now; }

static bool g_synced = true;
bool widget_schedule_time_is_synced(void) { return g_synced; }

struct widget_config_s { const char *kv[8][2]; int n; };
const char *widget_config_list_get_value(widget_config_t *h, const char *key)
{
    for (int i = 0; h && i < h->n; i++)
        if (strcmp(h->kv[i][0], key) == 0)
            return h->kv[i][1];
    return NULL;
}

static widget_t g_gw = { .type = WIDGET_TYPE_GOOGLE_CALENDAR, .pos_x = 8, .pos_y = 8, .width = 704, .height = 464 };
static widget_t g_aw = { .type = WIDGET_TYPE_APPLE_CALENDAR,  .pos_x = 8, .pos_y = 8, .width = 704, .height = 464 };
esp_err_t get_widget_by_type(const widget_type_t type, widget_t **w)
{
    *w = type == WIDGET_TYPE_GOOGLE_CALENDAR ? &g_gw : &g_aw;
    return ESP_OK;
}
bool widget_is_drawn(const widget_t *w) { return w->lv_obj != NULL && w->child != NULL; }
esp_err_t widget_run_update_data(widget_t *w) { (void)w; return ESP_OK; }
esp_err_t https_request_raw(const char *url, int method, const http_header_t *h, int n, const char *body, int body_len,
        char **out, int *status, int *len)
{ (void)url; (void)method; (void)h; (void)n; (void)body; (void)body_len; (void)out; (void)status; (void)len; return ESP_FAIL; }

/* the network: what the next request answers, and what the last one was */
typedef struct {
    esp_err_t   err;
    int         http;
    const char *body;
    int         calls;
    char        url[400];
    size_t      max_len;
    int         method;
    int         nh;
    char        hk[4][64], hv[4][400];
    char        req_body[800];
} net_t;
static net_t g_net;

static esp_err_t answer(char **out, int *status, int *len)
{
    *out = NULL;
    *status = g_net.err == ESP_OK ? g_net.http : -1;
    *len = 0;
    if (g_net.err != ESP_OK)
        return g_net.err;
    if (g_net.http >= 200 && g_net.http < 300 && g_net.body != NULL)
    {
        *len = (int)strlen(g_net.body);
        *out = malloc((size_t)*len + 1);                /* exact size, NUL-ended, as the real one */
        memcpy(*out, g_net.body, (size_t)*len + 1);
    }
    return ESP_OK;
}

esp_err_t https_get_limited(const char *url, size_t max_len, char **out, int *status, int *len)
{
    g_net.calls++;
    snprintf(g_net.url, sizeof(g_net.url), "%s", url);
    g_net.max_len = max_len;
    g_net.method = HTTP_METHOD_GET;
    g_net.nh = 0;
    g_net.req_body[0] = '\0';
    return answer(out, status, len);
}

esp_err_t https_request_limited(const char *url, esp_http_client_method_t method, const http_header_t *headers, size_t nh,
        const char *body, size_t body_len, size_t max_len, char **out, int *status, int *len)
{
    g_net.calls++;
    snprintf(g_net.url, sizeof(g_net.url), "%s", url);
    g_net.max_len = max_len;
    g_net.method = method;
    g_net.nh = (int)nh;
    for (size_t i = 0; i < nh && i < 4; i++)
    {
        snprintf(g_net.hk[i], sizeof(g_net.hk[i]), "%s", headers[i].key);
        snprintf(g_net.hv[i], sizeof(g_net.hv[i]), "%s", headers[i].value);
    }
    snprintf(g_net.req_body, sizeof(g_net.req_body), "%.*s", (int)body_len, body ? body : "");
    return answer(out, status, len);
}

/* ------------------------------------------------------------------ one widget, as the test drives it */

typedef struct {
    const char *name;
    widget_t   *w;
    esp_err_t (*draw)(lv_obj_t *);
    esp_err_t (*erase)(void);
    esp_err_t (*update)(void);
    esp_err_t (*update_data)(void);
    bool        caldav;
    widget_config_t cfg;
} kind_t;

static kind_t g_kinds[2] = {
    { .name = "google_calendar", .w = &g_gw, .draw = widget_google_calendar_draw, .erase = widget_google_calendar_erase,
      .update = widget_google_calendar_update, .update_data = widget_google_calendar_update_data, .caldav = false },
    { .name = "apple_calendar", .w = &g_aw, .draw = widget_apple_calendar_draw, .erase = widget_apple_calendar_erase,
      .update = widget_apple_calendar_update, .update_data = widget_apple_calendar_update_data, .caldav = true },
};

static void configure(kind_t *k, const char *url, const char *days, const char *max, const char *user, const char *pass)
{
    widget_config_t *c = &k->cfg;
    c->n = 0;
    c->kv[c->n][0] = k->caldav ? CFG_CALDAV_URL : GCAL_CFG_ICS_URL;
    c->kv[c->n++][1] = url;
    if (k->caldav)
    {
        c->kv[c->n][0] = CFG_USERNAME;
        c->kv[c->n++][1] = user;
        c->kv[c->n][0] = CFG_ASP;
        c->kv[c->n++][1] = pass;
    }
    c->kv[c->n][0] = "days_ahead";
    c->kv[c->n++][1] = days;
    c->kv[c->n][0] = "max_events";
    c->kv[c->n++][1] = max;
    k->w->config = c;
}

static lv_obj_t g_screen = { 3999 };

static char *draw(kind_t *k)
{
    k->w->lv_obj = NULL;
    k->w->child = NULL;
    stub_trace_reset();
    CHECK_EQ(k->draw(&g_screen), ESP_OK);
    return strdup(stub_trace());
}

/* the answer of the network for the next update */
static void net(esp_err_t err, int http, const char *body)
{
    g_net.err = err;
    g_net.http = http;
    g_net.body = body;
}

/* update_data: the return value in *ret, the LVGL calls it made as a new string */
static char *update(kind_t *k, esp_err_t *ret)
{
    stub_trace_reset();
    *ret = k->update_data();
    return strdup(stub_trace());
}

static bool shows(const char *trace, const char *text)
{
    char q[300];
    snprintf(q, sizeof(q), "\"%s\")", text);
    return strstr(trace, q) != NULL;
}

static int count_of(const char *trace, const char *needle)
{
    int n = 0;
    for (const char *p = trace; (p = strstr(p, needle)) != NULL; p += strlen(needle))
        n++;
    return n;
}

static const char *body_for(kind_t *k, const char *ics, char **keep)
{
    if (!k->caldav)
        return ics;
    *keep = to_multistatus(ics, 0, 0);
    return *keep;
}

static time_t at(int y, int m, int d, int h, int mi)        /* UTC */
{
    struct tm tm = { .tm_year = y - 1900, .tm_mon = m - 1, .tm_mday = d, .tm_hour = h, .tm_min = mi };
    return timegm(&tm);
}

/* a calendar of `n` events, one a day at 10:00 UTC from the 9th of December 2026, titled "Event 01"... */
static char *calendar_of(int n)
{
    sbuf_t b = { 0 };
    sb_str(&b, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//EKOS test//synthetic//EN\r\n");
    for (int i = 0; i < n; i++)
    {
        char e[400];
        const int day = 9 + i;                          /* the 9th of December onwards: 31 days, then January */
        const int y = day > 31 ? 2027 : 2026, m = day > 31 ? 1 : 12, d = day > 31 ? day - 31 : day;
        snprintf(e, sizeof(e), "BEGIN:VEVENT\r\nUID:ev-%d@synthetic.invalid\r\nDTSTART:%04d%02d%02dT100000Z\r\n"
                 "DTEND:%04d%02d%02dT110000Z\r\nSUMMARY:Event %02d\r\nEND:VEVENT\r\n", i + 1, y, m, d, y, m, d, i + 1);
        sb_str(&b, e);
    }
    sb_str(&b, "END:VCALENDAR\r\n");
    return b.p;
}

/* ------------------------------------------------------------------ 1. the same calendar, the same drawing */

static void test_same_drawing(void)
{
    static const struct { const char *file; time_t now; int days; } sets[] = {
        { "google_style.ics",           0, 30 },
        { "moved_occurrence.ics",       0, 21 },
        { "weekly_exdate.ics",          0, 30 },
        { "allday_multi.ics",           0, 14 },
        { "misc_text.ics",              0, 10 },
        { "until_count.ics",            0, 40 },
        { "real_feed_anonymised.ics",   0, 90 },
    };
    int compared = 0, events_drawn = 0;
    for (size_t s = 0; s < sizeof(sets) / sizeof(sets[0]); s++)
        for (int mode = 0; mode < 2; mode++)
        {
            char path[600];
            snprintf(path, sizeof(path), "%s/%s", g_ical_dir, sets[s].file);
            FILE *f = fopen(path, "rb");
            if (!f)
            {
                printf("cannot open %s\n", path);
                exit(2);
            }
            fseek(f, 0, SEEK_END);
            long n = ftell(f);
            fseek(f, 0, SEEK_SET);
            char *ics = malloc((size_t)n + 1);
            if (fread(ics, 1, (size_t)n, f) != (size_t)n)
                exit(2);
            ics[n] = '\0';
            fclose(f);

            g_now = at(2026, 12, 6, 12, 0);
            char days[8];
            snprintf(days, sizeof(days), "%d", sets[s].days);
            char *traces[2];
            for (int k = 0; k < 2; k++)
            {
                configure(&g_kinds[k], "https://example.invalid/cal", days, "16", USER_NAME, PASSWORD);
                free(draw(&g_kinds[k]));
                char *keep = NULL;
                const char *body = g_kinds[k].caldav ? (keep = to_multistatus(ics, mode, mode)) : ics;
                net(ESP_OK, g_kinds[k].caldav ? 207 : 200, body);
                esp_err_t ret;
                traces[k] = update(&g_kinds[k], &ret);
                CHECK_EQ(ret, ESP_OK);
                free(keep);
            }
            CHECK(strcmp(traces[0], traces[1]) == 0);
            if (strcmp(traces[0], traces[1]) != 0)
                printf("  %s (CalDAV layout %d): the drawings differ\n    google: %.200s\n    apple:  %.200s\n", sets[s].file, mode,
                        traces[0], traces[1]);
            events_drawn += count_of(traces[0], "style_font(");
            compared++;
            free(traces[0]);
            free(traces[1]);
            free(ics);
        }
    CHECK(events_drawn > 200);                          /* not two empty drawings that happen to agree */
    printf("  %d calendars drawn by both widgets, identical LVGL calls (%d font settings compared)\n", compared, events_drawn);
}

/* ------------------------------------------------------------------ 2. the same states in the same situations */

static void test_states(kind_t *k)
{
    char *t, *keep = NULL;
    esp_err_t ret;
    g_now = at(2026, 12, 8, 10, 0);
    g_synced = true;
    stub_free_internal = 80000;
    char *ics = calendar_of(3);
    const char *ok_body = body_for(k, ics, &keep);
    const int ok_http = k->caldav ? 207 : 200;

    /* nothing set: said at once, when the widget is drawn, and at every update, with nothing fetched */
    configure(k, "", "7", "16", "", "");
    t = draw(k);
    CHECK(shows(t, "No calendar set"));
    free(t);
    g_net.calls = 0;
    t = update(k, &ret);
    CHECK_EQ(ret, ESP_OK);
    CHECK(shows(t, "No calendar set"));
    CHECK_EQ(g_net.calls, 0);
    free(t);
    configure(k, "   ", "7", "16", USER_NAME, PASSWORD);
    t = update(k, &ret);
    CHECK(shows(t, "No calendar set") && g_net.calls == 0);
    free(t);
    if (k->caldav)
    {
        /* an account that is not filled in is not a calendar either: no request with an empty password */
        configure(k, "https://example.invalid/cal", "7", "16", "", PASSWORD);
        t = draw(k);
        CHECK(shows(t, "No calendar set"));
        free(t);
        t = update(k, &ret);
        CHECK(ret == ESP_OK && shows(t, "No calendar set") && g_net.calls == 0);
        free(t);
        configure(k, "https://example.invalid/cal", "7", "16", USER_NAME, "");
        t = update(k, &ret);
        CHECK(ret == ESP_OK && shows(t, "No calendar set") && g_net.calls == 0);
        free(t);
    }

    /* a bad address: a state, nothing fetched; not "Loading..." */
    configure(k, "ftp://example.invalid/cal", "7", "16", USER_NAME, PASSWORD);
    free(draw(k));
    t = update(k, &ret);
    CHECK(ret == ESP_FAIL && shows(t, "Check the calendar address") && g_net.calls == 0);
    free(t);

    /* the clock is not set: no window to ask for */
    configure(k, "https://example.invalid/cal", "7", "16", USER_NAME, PASSWORD);
    free(draw(k));
    g_synced = false;
    t = update(k, &ret);
    CHECK(ret == ESP_FAIL && shows(t, "Time not synced") && g_net.calls == 0);
    free(t);
    g_synced = true;

    /* not enough internal RAM for TLS: nothing drawn, nothing fetched, the widget will be run again; but no TLS, no wait */
    stub_free_internal = 45000;
    net(ESP_OK, ok_http, ok_body);
    t = update(k, &ret);
    CHECK(ret == ESP_FAIL && g_net.calls == 0 && strstr(t, "set_text") == NULL && strstr(t, "clean") == NULL);
    free(t);
    configure(k, "http://192.168.1.20/cal", "7", "16", USER_NAME, PASSWORD);
    t = update(k, &ret);
    CHECK(ret == ESP_OK && g_net.calls == 1 && shows(t, "Event 01"));
    free(t);
    stub_free_internal = 80000;
    configure(k, "https://example.invalid/cal", "7", "16", USER_NAME, PASSWORD);

    /* what the network says, and the state each case gives */
    static const struct { esp_err_t err; int http; const char *text; } cases[] = {
        { ESP_FAIL,                 -1,  "Calendar unavailable" },
        { ESP_ERR_INVALID_SIZE,     200, "Calendar too big" },
        { ESP_ERR_NO_MEM,           -1,  "Calendar unavailable" },
        { ESP_ERR_INVALID_RESPONSE, 200, "Calendar unavailable" },
        { ESP_OK,                   401, "Check the calendar address" },
        { ESP_OK,                   403, "Check the calendar address" },
        { ESP_OK,                   404, "Check the calendar address" },
        { ESP_OK,                   410, "Check the calendar address" },
        { ESP_OK,                   500, "Calendar unavailable" },
        { ESP_OK,                   503, "Calendar unavailable" },
        { ESP_OK,                   429, "Calendar unavailable" },
        { ESP_OK,                   301, "Calendar unavailable" },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
    {
        free(draw(k));
        net(cases[i].err, cases[i].http, ok_body);
        t = update(k, &ret);
        CHECK(ret == ESP_FAIL);
        CHECK(shows(t, cases[i].text));
        if (!shows(t, cases[i].text))
            printf("  %s: err %d http %d: wanted \"%s\"\n    %.160s\n", k->name, cases[i].err, cases[i].http, cases[i].text, t);
        free(t);
    }

    /* an answer that is not a calendar: a page (a login form behind a 200), then one cut short */
    free(draw(k));
    net(ESP_OK, ok_http, "<html><body>Sign in to continue</body></html>");
    t = update(k, &ret);
    CHECK(ret == ESP_FAIL && shows(t, "Not a calendar feed"));
    free(t);
    {
        char cut[200];
        snprintf(cut, sizeof(cut), "%.*s", k->caldav ? 60 : 90, ok_body);
        net(ESP_OK, ok_http, cut);
        t = update(k, &ret);
        CHECK(ret == ESP_FAIL && (shows(t, "Calendar unavailable") || shows(t, "Not a calendar feed")));
        CHECK(!shows(t, "Loading..."));
        free(t);
    }

    /* the good case, then failures: what was read stays while it is still on, then the state */
    free(draw(k));
    net(ESP_OK, ok_http, ok_body);
    t = update(k, &ret);
    CHECK(ret == ESP_OK && shows(t, "Event 01") && shows(t, "Event 02") && shows(t, "Event 03") && !shows(t, "Loading..."));
    free(t);
    net(ESP_OK, 500, NULL);
    t = update(k, &ret);
    CHECK(ret == ESP_FAIL && shows(t, "Event 01") && shows(t, "Event 03") && !shows(t, "Calendar unavailable"));
    free(t);
    g_now = at(2026, 12, 9, 10, 30);                    /* Event 01 is on (until 11:00) */
    t = update(k, &ret);
    CHECK(ret == ESP_FAIL && shows(t, "Event 01") && shows(t, "Event 02"));
    free(t);
    g_now = at(2026, 12, 9, 11, 30);                    /* Event 01 is over */
    t = update(k, &ret);
    CHECK(ret == ESP_FAIL && !shows(t, "Event 01") && shows(t, "Event 02") && shows(t, "Event 03"));
    free(t);
    g_now = at(2026, 12, 12, 0, 0);                     /* all over: the state, not an empty list */
    t = update(k, &ret);
    CHECK(ret == ESP_FAIL && shows(t, "Calendar unavailable"));
    free(t);
    /* and a calendar with nothing on: the list is empty, not a failure */
    g_now = at(2026, 12, 8, 10, 0);
    char *empty = k->caldav ? strdup("<multistatus xmlns=\"DAV:\"/>") : strdup("BEGIN:VCALENDAR\r\nVERSION:2.0\r\nEND:VCALENDAR\r\n");
    net(ESP_OK, ok_http, empty);
    t = update(k, &ret);
    CHECK(ret == ESP_OK && shows(t, "No upcoming events"));
    free(t);
    free(empty);
    /* an address that is taken away: what was shown is not kept */
    net(ESP_OK, ok_http, ok_body);
    t = update(k, &ret);
    CHECK(ret == ESP_OK && shows(t, "Event 01"));
    free(t);
    configure(k, "", "7", "16", USER_NAME, PASSWORD);
    t = update(k, &ret);
    CHECK(ret == ESP_OK && shows(t, "No calendar set") && !shows(t, "Event 01"));
    free(t);

    free(keep);
    free(ics);
}

/* ------------------------------------------------------------------ 3. the request, and what is never logged */

static void test_request(void)
{
    char *t;
    esp_err_t ret;
    g_now = at(2026, 12, 8, 10, 0);
    g_net.calls = 0;
    char *ics = calendar_of(2);

    kind_t *g = &g_kinds[0];
    configure(g, "webcal://example.invalid/private/" SECRET_URL_PART "/basic.ics", "7", "16", NULL, NULL);
    free(draw(g));
    net(ESP_OK, 200, ics);
    t = update(g, &ret);
    CHECK(ret == ESP_OK && shows(t, "Event 01"));
    free(t);
    CHECK_EQ(g_net.calls, 1);
    CHECK(strcmp(g_net.url, "https://example.invalid/private/" SECRET_URL_PART "/basic.ics") == 0);   /* webcal is https */
    CHECK_EQ(g_net.max_len, CAL_FEED_BODY_MAX);
    CHECK_EQ(g_net.method, HTTP_METHOD_GET);

    kind_t *a = &g_kinds[1];
    char *xml = to_multistatus(ics, 0, 0);
    configure(a, "  https://caldav.example.invalid/1234567890/calendars/home/  ", "7", "16", USER_NAME, PASSWORD);
    free(draw(a));
    net(ESP_OK, 207, xml);
    t = update(a, &ret);
    CHECK(ret == ESP_OK && shows(t, "Event 01") && shows(t, "Event 02"));
    free(t);
    CHECK_EQ(g_net.calls, 2);
    CHECK(strcmp(g_net.url, "https://caldav.example.invalid/1234567890/calendars/home/") == 0);
    CHECK_EQ(g_net.method, HTTP_METHOD_REPORT);
    CHECK_EQ(g_net.max_len, CAL_FEED_BODY_MAX);
    CHECK_EQ(g_net.nh, 3);
    CHECK(strcmp(g_net.hk[0], "Authorization") == 0 && strcmp(g_net.hv[0], "Basic bWVAaWNsb3VkLmNvbTphYmNkLWVmZ2gtaWprbC1tbm9w") == 0);
    CHECK(strcmp(g_net.hk[1], "Content-Type") == 0 && strstr(g_net.hv[1], "application/xml") != NULL);
    CHECK(strcmp(g_net.hk[2], "Depth") == 0 && strcmp(g_net.hv[2], "1") == 0);
    CHECK(strstr(g_net.req_body, "<c:calendar-query") != NULL);
    CHECK(strstr(g_net.req_body, "<c:time-range start=\"20261208T100000Z\" end=\"20261215T100000Z\"/>") != NULL);   /* 7 days */
    configure(a, "https://caldav.example.invalid/cal/", "30", "16", USER_NAME, PASSWORD);
    free(draw(a));
    t = update(a, &ret);
    free(t);
    CHECK(strstr(g_net.req_body, "start=\"20261208T100000Z\" end=\"20270107T100000Z\"") != NULL);                   /* 30 days */
    /* a setting that is not a number: the default, as google_calendar always did */
    configure(a, "https://caldav.example.invalid/cal/", "soon", "many", USER_NAME, PASSWORD);
    t = update(a, &ret);
    free(t);
    CHECK(strstr(g_net.req_body, "end=\"20261215T100000Z\"") != NULL);
    /* the week view (704 x 464, view = week): the request is for the whole week, Monday 00:00 to the next Monday 00:00 (the zone of the test is Brussels: 23:00 UTC the evening before), the days that
     * are over included (now is Tuesday 10:00, the list asks from now). Not days_ahead. */
    configure(a, "https://caldav.example.invalid/cal/", "3", "5", USER_NAME, PASSWORD);
    a->cfg.kv[a->cfg.n][0] = "view";
    a->cfg.kv[a->cfg.n++][1] = "week";
    free(draw(a));
    t = update(a, &ret);
    free(t);
    CHECK(strstr(g_net.req_body, "<c:time-range start=\"20261206T230000Z\" end=\"20261213T230000Z\"/>") != NULL);
    CHECK(strstr(g_net.req_body, "end=\"20261211") == NULL);                                                 /* not days_ahead (3) */
    g_now = at(2026, 12, 13, 22, 30);                   /* Sunday 23:30 in Brussels (at() is UTC): still the week of Monday 7 */
    net(ESP_OK, 207, xml);
    t = update(a, &ret);
    free(t);
    CHECK(strstr(g_net.req_body, "start=\"20261206T230000Z\" end=\"20261213T230000Z\"") != NULL);
    g_now = at(2026, 12, 13, 23, 0);                    /* Monday 00:00 in Brussels: the next week */
    net(ESP_OK, 207, xml);
    t = update(a, &ret);
    free(t);
    CHECK(strstr(g_net.req_body, "start=\"20261213T230000Z\" end=\"20261220T230000Z\"") != NULL);
    g_now = at(2026, 12, 8, 10, 0);

    /* a user name the scheme cannot carry: no request, a state */
    configure(a, "https://caldav.example.invalid/cal/", "7", "16", "a:b", PASSWORD);
    free(draw(a));
    const int before = g_net.calls;
    t = update(a, &ret);
    CHECK(ret == ESP_FAIL && shows(t, "Calendar unavailable"));
    CHECK_EQ(g_net.calls, before);                      /* the request was not made */
    free(t);

    /* the log has sizes and counts: never the address, the account, a title */
    const char *log = stub_log_text();
    CHECK(strlen(log) > 100);
    CHECK(strstr(log, SECRET_URL_PART) == NULL);
    CHECK(strstr(log, "example.invalid") == NULL);
    CHECK(strstr(log, PASSWORD) == NULL);
    CHECK(strstr(log, USER_NAME) == NULL);
    CHECK(strstr(log, "Basic ") == NULL);
    CHECK(strstr(log, "bWVAaWNsb3Vk") == NULL);
    CHECK(strstr(log, "Event 0") == NULL);
    free(xml);
    free(ics);
}

/* ------------------------------------------------------------------ 4. the most events, and what is cut */

static void test_cap(kind_t *k)
{
    char *t, *keep = NULL;
    esp_err_t ret;
    g_now = at(2026, 12, 8, 10, 0);
    const int total = CAL_FEED_MAX_EVENTS + 9;
    char *ics = calendar_of(total);
    const char *body = body_for(k, ics, &keep);
    const int http = k->caldav ? 207 : 200;

    /* more events than the cap: the nearest are shown, the farthest are cut, never the other way round */
    configure(k, "https://example.invalid/cal", "366", "99", USER_NAME, PASSWORD);
    free(draw(k));
    net(ESP_OK, http, body);
    t = update(k, &ret);
    CHECK(ret == ESP_OK);
    CHECK_EQ(count_of(t, "\"Event "), CAL_FEED_MAX_EVENTS);
    char title[32];
    snprintf(title, sizeof(title), "Event %02d", 1);
    CHECK(shows(t, title));
    snprintf(title, sizeof(title), "Event %02d", CAL_FEED_MAX_EVENTS);
    CHECK(shows(t, title));
    snprintf(title, sizeof(title), "Event %02d", CAL_FEED_MAX_EVENTS + 1);
    CHECK(!shows(t, title));
    free(t);

    /* the setting lowers it */
    configure(k, "https://example.invalid/cal", "366", "3", USER_NAME, PASSWORD);
    t = update(k, &ret);
    CHECK(ret == ESP_OK && count_of(t, "\"Event ") == 3 && shows(t, "Event 01") && shows(t, "Event 03") && !shows(t, "Event 04"));
    free(t);
    configure(k, "https://example.invalid/cal", "366", "1", USER_NAME, PASSWORD);
    t = update(k, &ret);
    CHECK(ret == ESP_OK && count_of(t, "\"Event ") == 1 && shows(t, "Event 01"));
    free(t);

    /* the window: days_ahead 3 from the 8th at 10:00 UTC reaches the 11th at 10:00: events of the 9th and 10th (the 11th at
     * 10:00 is the end of the window, not in it) */
    configure(k, "https://example.invalid/cal", "3", "16", USER_NAME, PASSWORD);
    t = update(k, &ret);
    CHECK(ret == ESP_OK && count_of(t, "\"Event ") == 2 && shows(t, "Event 01") && shows(t, "Event 02"));
    free(t);

    /* LVGL objects made for the most events: counted (a frame of two, a day: 3, an event: 3, or 2 when it has no hours) */
    configure(k, "https://example.invalid/cal", "366", "99", USER_NAME, PASSWORD);
    t = update(k, &ret);
    const int objs = count_of(t, "obj_create(") + count_of(t, "label_create(");
    CHECK_EQ(objs, CAL_FEED_MAX_EVENTS * 6);            /* one event a day: 3 for the day, 3 for the event */
    printf("  %s, %d events on %d days: %d LVGL objects\n", k->name, CAL_FEED_MAX_EVENTS, CAL_FEED_MAX_EVENTS, objs);
    free(t);
    free(keep);
    free(ics);
}

/* ------------------------------------------------------------------ 5. the life of the widget */

static void test_lifecycle(kind_t *k)
{
    esp_err_t ret;
    configure(k, "https://example.invalid/cal", "7", "16", USER_NAME, PASSWORD);
    k->w->lv_obj = NULL;
    k->w->child = NULL;
    /* never drawn: an update of the data and an erase do nothing wrong */
    char *t = update(k, &ret);
    CHECK_EQ(ret, ESP_FAIL);
    CHECK(strstr(t, "set_text") == NULL);
    free(t);
    CHECK_EQ(k->erase(), ESP_OK);
    CHECK_EQ(k->update(), ESP_OK);
    free(draw(k));
    CHECK(k->w->lv_obj != NULL && k->w->child != NULL);
    stub_trace_reset();
    CHECK_EQ(k->update(), ESP_OK);                      /* the box moved or resized */
    CHECK(strstr(stub_trace(), "size(") != NULL && strstr(stub_trace(), "pos(") != NULL);
    CHECK_EQ(k->erase(), ESP_OK);
    CHECK(k->w->lv_obj == NULL && k->w->child == NULL);
    CHECK_EQ(k->erase(), ESP_OK);                       /* twice */
    t = update(k, &ret);
    CHECK_EQ(ret, ESP_FAIL);                            /* erased: the data update is refused, not run on nothing */
    free(t);
    free(draw(k));                                      /* drawn again: back to "Loading..." until the next update */
    free(draw(k));                                      /* a second draw without an erase between */
}

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        printf("usage: test_calendar_widgets <ical fixtures>\n");
        return 2;
    }
    g_ical_dir = argv[1];
    setenv("TZ", PARIS, 1);
    tzset();

    test_same_drawing();
    for (int k = 0; k < 2; k++)
    {
        test_states(&g_kinds[k]);
        test_cap(&g_kinds[k]);
        test_lifecycle(&g_kinds[k]);
    }
    test_request();

    printf("calendar widgets: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
