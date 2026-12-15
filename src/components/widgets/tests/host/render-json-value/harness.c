/* Host test and render of the real widget/json_value.c on the real LVGL 9.2.2 (the managed component of the tree), with the
 * real fonts, the real json_path.c, json_value_logic.c, widget_frame.c, and a scripted network in place of
 * https_request_limited(): what the widget asks (how many requests, which headers), what it does with each answer (the text of
 * each row, the return value), what it logs, and how it looks on the board's display (800 x 480, I1, no antialiasing).
 * Usage: harness [out-dir]. With an out-dir, each scenario writes <name>.pbm (the box of the widget, P4, 1 = black).
 * Exit status 0 = every check passed. The documents and the addresses are SYNTHETIC; the token is a dummy. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "lvgl.h"
#include "widget.h"
#include "widget/json_value.h"
#include "HTTPS_request.h"
#include "esp_heap_caps.h"
#include "wifi.h"

#define W 800
#define H 480

static int g_checks, g_failed;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_STR(a, b) do { const char *x_ = (a), *y_ = (b); g_checks++; if (strcmp(x_, y_) != 0) { g_failed++; \
    printf("FAIL %s:%d: %s is \"%s\", wanted \"%s\"\n", __FILE__, __LINE__, #a, x_, y_); } } while (0)

#define TOKEN "Bearer dummy-token-0123456789"

/* ------------------------------------------------------------------ the platform */

static char g_log[1 << 16];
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
size_t harness_free_internal = 120000;
size_t harness_free_psram = 8000000;
static bool g_link = true;
struct harness_event_group { int unused; };
static struct harness_event_group g_eg;
EventGroupHandle_t s_wifi_event_group = &g_eg;
EventBits_t xEventGroupGetBits(EventGroupHandle_t g) { (void)g; return g_link ? WIFI_STA_CONNECTED_BIT : 0; }

static widget_t g_widget = { .type = WIDGET_TYPE_JSON_VALUE, .pos_x = 8, .pos_y = 8, .width = 400, .height = 300 };
esp_err_t get_widget_by_type(const widget_type_t type, widget_t **w)
{
    if (type != WIDGET_TYPE_JSON_VALUE)
        return ESP_FAIL;
    *w = &g_widget;
    return ESP_OK;
}
bool widget_is_drawn(const widget_t *w) { return w != NULL && w->lv_obj != NULL && w->child != NULL; }

/* ------------------------------------------------------------------ the network: a table of answers */

typedef struct {
    const char *url;
    esp_err_t   err;                    /* what the call returns */
    int         status;                 /* what it says in *out_status */
    const char *body;                   /* a 2xx body */
    size_t      body_len;               /* when the body is made of a pattern: the length (0: strlen) */
    bool        needs_token;            /* 401 without the Authorization header of the test */
} route_t;

static char g_big[100 * 1024];

#define ROUTE_BIG 17                    /* index of the route that serves g_big */

static route_t g_routes[] = {
    { "http://ha.test/api/states/sensor.temp", ESP_OK, 200,
        "{\"entity_id\":\"sensor.temp\",\"state\":\"21.53\",\"attributes\":{\"unit_of_measurement\":\"\xC2\xB0" "C\",\"friendly_name\":\"Living room temperature\"}}", 0, true },
    { "http://ha.test/api/states/sensor.hum", ESP_OK, 200, "{\"state\":\"55.2\",\"attributes\":{}}", 0, true },
    { "http://ha.test/api/states/light.kitchen", ESP_OK, 200, "{\"state\":\"on\"}", 0, true },
    { "http://esp.test/sensor/power", ESP_OK, 200, "{\"id\":\"sensor-power\",\"value\":1234.567,\"state\":\"1234.6 W\",\"on\":false,\"nothing\":null}", 0, false },
    { "http://api.test/prices", ESP_OK, 200, "{\"data\":[{\"price\":{\"eur\":98234.5}},{\"price\":{\"eur\":1.5}}],\"long\":\"A very long text that does not fit in any row of the widget at all\"}", 0, false },
    { "https://tls.test/x", ESP_OK, 200, "{\"v\":7}", 0, false },
    { "http://bad.test/401", ESP_OK, 401, NULL, 0, false },
    { "http://bad.test/404", ESP_OK, 404, NULL, 0, false },
    { "http://bad.test/500", ESP_OK, 500, NULL, 0, false },
    { "http://bad.test/redirect", ESP_OK, 302, NULL, 0, false },
    { "http://bad.test/text", ESP_OK, 200, "<html><body>Hello</body></html>", 0, false },
    { "http://bad.test/empty", ESP_OK, 200, "", 0, false },
    { "http://bad.test/cut", ESP_OK, 200, "{\"v\":1,\"w\":", 0, false },
    { "http://bad.test/big", ESP_ERR_INVALID_SIZE, 200, NULL, 0, false },
    { "http://bad.test/bigchunked", ESP_ERR_INVALID_SIZE, 200, NULL, 0, false },
    { "http://bad.test/closed", ESP_FAIL, -1, NULL, 0, false },
    { "http://bad.test/nomem", ESP_ERR_NO_MEM, 200, NULL, 0, false },
    { "http://bad.test/json64k", ESP_OK, 200, g_big, 0, false },
    { "http://spec.test/v", ESP_OK, 200, "{\"temp\":21.5,\"hum\":48,\"gold\":2340,\"power\":1.82,\"door\":true,\"closed\":false,\"nothing\":null,"
        "\"empty\":\"\",\"forecast\":\"Partly cloudy with a chance of rain later\",\"huge\":123456789012.5}", 0, false },
    { NULL, 0, 0, NULL, 0, false },
};

typedef struct {
    int     calls;
    char    url[8][300];
    int     auth_sent[8];               /* the Authorization header was the one of the test */
    int     auth_other[8];              /* an Authorization header that is not */
    int     accept_json[8];
    int     nheaders[8];
    size_t  max_len[8];
} net_t;
static net_t g_net;
static void net_reset(void) { memset(&g_net, 0, sizeof(g_net)); }

esp_err_t https_request_limited(const char *url, esp_http_client_method_t method, const http_header_t *headers, size_t nh,
        const char *body, size_t body_len, size_t max_len, char **out, int *status, int *len)
{
    const int i = g_net.calls < 8 ? g_net.calls : 7;
    g_net.calls++;
    *out = NULL;
    *status = -1;
    *len = 0;
    snprintf(g_net.url[i], sizeof(g_net.url[i]), "%s", url);
    g_net.max_len[i] = max_len;
    g_net.nheaders[i] = (int)nh;
    CHECK(method == HTTP_METHOD_GET && body == NULL && body_len == 0);
    bool token = false;
    for (size_t k = 0; k < nh; k++)
    {
        if (strcmp(headers[k].key, "Authorization") == 0)
        {
            if (strcmp(headers[k].value, TOKEN) == 0)
            {
                g_net.auth_sent[i] = 1;
                token = true;
            }
            else
                g_net.auth_other[i] = 1;
        }
        if (strcmp(headers[k].key, "Accept") == 0 && strcmp(headers[k].value, "application/json") == 0)
            g_net.accept_json[i] = 1;
    }
    for (const route_t *r = g_routes; r->url; r++)
    {
        if (strcmp(r->url, url) != 0)
            continue;
        if (r->err != ESP_OK)
        {
            *status = r->status;
            return r->err;
        }
        *status = (r->needs_token && !token) ? 401 : r->status;
        if (*status >= 200 && *status < 300 && r->body != NULL)
        {
            const size_t n = r->body_len ? r->body_len : strlen(r->body);
            *out = malloc(n + 1);
            memcpy(*out, r->body, n);
            (*out)[n] = '\0';
            *len = (int)n;
        }
        return ESP_OK;
    }
    return ESP_FAIL;                    /* a name that does not resolve */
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

static void settle(void)
{
    for (int i = 0; i < 4; i++)
        lv_refr_now(NULL);
}

/* ------------------------------------------------------------------ scenarios */

static lv_obj_t *g_screen;
static const char *g_out;

typedef struct { const char *key; const char *value; } kv_t;

static void set_config(const kv_t *kv)
{
    widget_config_list_free(g_widget.config);
    g_widget.config = NULL;
    for (; kv && kv->key; kv++)
        g_widget.config = widget_config_list_create_node(g_widget.config, kv->key, kv->value);
}

static json_value_t *child(void) { return (json_value_t *)g_widget.child; }

/* A scenario: size, settings, link, then draw and one update. Returns the return value of the update. */
static esp_err_t run(const char *name, int w, int h, const kv_t *kv, bool link)
{
    if (g_widget.lv_obj != NULL)
        widget_json_value_erase();
    g_widget.width = (uint16_t)w;
    g_widget.height = (uint16_t)h;
    g_link = link;
    set_config(kv);
    net_reset();
    log_reset();
    CHECK(widget_json_value_draw(g_screen) == ESP_OK);
    settle();
    const esp_err_t r = widget_json_value_update_data();
    settle();
    write_box(g_out, name, g_widget.pos_x, g_widget.pos_y, w, h);
    return r;
}

static void no_secret_in_log(const char *what)
{
    g_checks++;
    if (strstr(g_log, "dummy-token") || strstr(g_log, "ha.test") || strstr(g_log, "esp.test") || strstr(g_log, "api.test") ||
            strstr(g_log, "bad.test") || strstr(g_log, "tls.test") || strstr(g_log, "spec.test") || strstr(g_log, "21.5") || strstr(g_log, "Living"))
    {
        g_failed++;
        printf("FAIL the log of \"%s\" holds an address, the token or a value:\n%s\n", what, g_log);
    }
}

#define HA "http://ha.test/api/states/"

static void scenario_four_lines(void)
{
    const kv_t kv[] = {
        { "label_1", "Living room" }, { "url_1", HA "sensor.temp" }, { "path_1", "state" }, { "unit_1", "\xC2\xB0" "C" },
        { "label_2", "Humidity" }, { "url_2", HA "sensor.hum" }, { "path_2", "state" }, { "unit_2", "%" },
        { "label_3", "Power" }, { "url_3", "http://esp.test/sensor/power" }, { "path_3", "value" }, { "unit_3", "W" },
        { "label_4", "Kitchen" }, { "url_4", HA "light.kitchen" }, { "path_4", "state" },
        { "decimals_1", "1" }, { "decimals_2", "1" }, { "decimals_3", "1" }, { "decimals_4", "1" }, { "authorization", TOKEN }, { NULL, NULL } };
    CHECK(run("four_lines", 400, 300, kv, true) == ESP_OK);
    json_value_t *c = child();
    CHECK(c != NULL && c->rows == 4);
    CHECK_STR(c->row[0].label, "Living room"); CHECK_STR(c->row[0].text, "21.5"); CHECK_STR(c->row[0].unit, "\xC2\xB0" "C"); CHECK(c->row[0].kind == JV_KIND_NUMBER);
    CHECK_STR(c->row[1].text, "55.2"); CHECK_STR(c->row[1].unit, "%");
    CHECK_STR(c->row[2].text, "1234.6"); CHECK_STR(c->row[2].unit, "W");
    CHECK_STR(c->row[3].text, "on"); CHECK(c->row[3].kind == JV_KIND_TEXT); CHECK_STR(c->row[3].label, "Kitchen");   /* HA says "on" as a text */
    CHECK(g_net.calls == 4);
    for (int i = 0; i < 4; i++)
        CHECK(g_net.accept_json[i] == 1 && g_net.max_len[i] == 64u * 1024u);
    /* the Authorization header is sent as it is to every request, and is the only one */
    CHECK(g_net.auth_sent[0] && g_net.auth_sent[1] && g_net.auth_sent[2] && g_net.auth_sent[3]);
    CHECK(!g_net.auth_other[0] && g_net.nheaders[0] == 2);
    no_secret_in_log("four lines");
}

static void scenario_same_address(void)
{
    const kv_t kv[] = {
        { "label_1", "Temperature" }, { "url_1", HA "sensor.temp" }, { "path_1", "state" },
        { "label_2", "Unit" }, { "path_2", "attributes.unit_of_measurement" },                  /* the address of line 1 */
        { "label_3", "Name" }, { "path_3", "attributes.friendly_name" },
        { "label_4", "Same again" }, { "url_4", HA "sensor.temp" }, { "path_4", "entity_id" },    /* the same address, written again */
        { "authorization", TOKEN }, { NULL, NULL } };
    CHECK(run("same_address", 400, 300, kv, true) == ESP_OK);
    json_value_t *c = child();
    CHECK(c->rows == 4 && g_net.calls == 1);
    CHECK_STR(c->row[0].text, "21.53"); CHECK_STR(c->row[1].text, "\xC2\xB0" "C"); CHECK_STR(c->row[2].text, "Living room temperature");
    CHECK_STR(c->row[3].text, "sensor.temp");
}

static void scenario_no_token(void)
{
    const kv_t kv[] = { { "label_1", "Living room" }, { "url_1", HA "sensor.temp" }, { "path_1", "state" }, { NULL, NULL } };
    CHECK(run("no_token", 400, 300, kv, true) == ESP_OK);          /* a 401 is something to read, not a try again */
    json_value_t *c = child();
    CHECK(c->rows == 1 && g_net.calls == 1 && g_net.nheaders[0] == 1 && !g_net.auth_sent[0] && !g_net.auth_other[0]);
    CHECK_STR(c->row[0].text, "HTTP 401"); CHECK(c->row[0].kind == JV_KIND_ERROR);
}

static void scenario_errors(void)
{
    const kv_t kv[] = {
        { "label_1", "Not allowed" }, { "url_1", "http://bad.test/401" }, { "path_1", "v" },
        { "label_2", "A web page" }, { "url_2", "http://bad.test/text" }, { "path_2", "v" },
        { "label_3", "Too big" }, { "url_3", "http://bad.test/big" }, { "path_3", "v" },
        { "label_4", "Wrong path" }, { "url_4", "http://esp.test/sensor/power" }, { "path_4", "nothing.here" },
        { NULL, NULL } };
    CHECK(run("errors", 400, 300, kv, true) == ESP_OK);            /* none of these is cured by waiting */
    json_value_t *c = child();
    CHECK(c->rows == 4);
    CHECK_STR(c->row[0].text, "HTTP 401"); CHECK_STR(c->row[1].text, "Not JSON"); CHECK_STR(c->row[2].text, "Response too large");
    CHECK_STR(c->row[3].text, "Path not found");
    for (int i = 0; i < 4; i++)
        CHECK(c->row[i].kind == JV_KIND_ERROR);
    no_secret_in_log("errors");

    const kv_t kv2[] = {
        { "url_1", "http://bad.test/closed" }, { "path_1", "v" },
        { "url_2", "http://bad.test/500" }, { "path_2", "v" },
        { "url_3", "http://bad.test/redirect" }, { "path_3", "v" },
        { "url_4", "http://bad.test/nomem" }, { "path_4", "v" }, { NULL, NULL } };
    CHECK(run("errors_transient", 400, 300, kv2, true) == ESP_FAIL);   /* nothing to show, and another try may cure it */
    c = child();
    CHECK_STR(c->row[0].text, "No network"); CHECK_STR(c->row[1].text, "HTTP 500"); CHECK_STR(c->row[2].text, "HTTP 302");
    CHECK_STR(c->row[3].text, "No memory");

    const kv_t kv3[] = {
        { "url_1", "http://bad.test/empty" }, { "path_1", "v" },
        { "url_2", "http://bad.test/cut" }, { "path_2", "v" },
        { "url_3", "http://bad.test/404" }, { "path_3", "v" },
        { "url_4", "http://bad.test/bad address" }, { "path_4", "v" }, { NULL, NULL } };
    CHECK(run("errors_more", 400, 300, kv3, true) == ESP_OK);
    c = child();
    CHECK_STR(c->row[0].text, "Not JSON"); CHECK_STR(c->row[1].text, "Not JSON"); CHECK_STR(c->row[2].text, "HTTP 404");
    CHECK_STR(c->row[3].text, "Bad address");
    CHECK(g_net.calls == 3);                                       /* an address that is not one is not requested */
}

static void scenario_mixed(void)
{
    /* one line works, one does not: the one that works is shown and the update succeeds, even when the other line failed
     * for a reason that another try could cure */
    const kv_t kv[] = {
        { "label_1", "Power" }, { "url_1", "http://esp.test/sensor/power" }, { "path_1", "value" }, { "unit_1", "W" },
        { "label_2", "Gone" }, { "url_2", "http://bad.test/closed" }, { "path_2", "v" }, { "decimals_1", "0" }, { "decimals_2", "0" }, { NULL, NULL } };
    CHECK(run("mixed", 400, 300, kv, true) == ESP_OK);
    json_value_t *c = child();
    CHECK(c->rows == 2 && c->row[0].kind == JV_KIND_NUMBER);
    CHECK_STR(c->row[0].text, "1235"); CHECK_STR(c->row[1].text, "No network");
}

static void scenario_no_address(void)
{
    CHECK(run("no_address", 400, 300, (kv_t[]){ { "label_1", "Nothing yet" }, { NULL, NULL } }, true) == ESP_OK);
    json_value_t *c = child();
    CHECK(c->rows == 0 && g_net.calls == 0);
    CHECK_STR(c->notice, "No address");
    CHECK(run("no_address_fresh", 400, 300, (kv_t[]){ { NULL, NULL } }, true) == ESP_OK);
    CHECK(child()->rows == 0);
    CHECK_STR(child()->notice, "No address");
    CHECK(run("no_address_path", 400, 300, (kv_t[]){ { "path_1", "state" }, { NULL, NULL } }, true) == ESP_OK);
    CHECK_STR(child()->notice, "No address");
    /* the first draw already says it: never "Loading..." */
    widget_json_value_erase();
    set_config((kv_t[]){ { NULL, NULL } });
    CHECK(widget_json_value_draw(g_screen) == ESP_OK);
    CHECK_STR(child()->notice, "No address");
    settle();
    /* a line with an address: its label and "..." before the first update */
    widget_json_value_erase();
    set_config((kv_t[]){ { "label_1", "Living room" }, { "url_1", HA "sensor.temp" }, { "path_1", "state" }, { "unit_1", "C" }, { NULL, NULL } });
    CHECK(widget_json_value_draw(g_screen) == ESP_OK);
    CHECK(child()->rows == 1 && child()->row[0].kind == JV_KIND_PENDING);
    CHECK_STR(child()->row[0].text, "..."); CHECK_STR(child()->row[0].label, "Living room");
    settle();
    write_box(g_out, "first_draw", g_widget.pos_x, g_widget.pos_y, g_widget.width, g_widget.height);
}

static void scenario_no_network(void)
{
    const kv_t kv[] = { { "label_1", "Living room" }, { "url_1", HA "sensor.temp" }, { "path_1", "state" },
        { "url_2", "https://tls.test/x" }, { "path_2", "v" }, { NULL, NULL } };
    CHECK(run("no_network", 400, 300, kv, false) == ESP_FAIL);
    json_value_t *c = child();
    CHECK(c->rows == 2 && g_net.calls == 0);
    CHECK_STR(c->row[0].text, "No network"); CHECK_STR(c->row[1].text, "No network");
}

static void scenario_never_stale(void)
{
    /* a value, then a failure: the failure is shown, not the value of before; then the value again */
    const kv_t kv[] = { { "label_1", "Power" }, { "url_1", "http://esp.test/sensor/power" }, { "path_1", "value" }, { NULL, NULL } };
    CHECK(run("stale_1", 400, 300, kv, true) == ESP_OK);
    CHECK_STR(child()->row[0].text, "1234.567");
    g_link = false;
    CHECK(widget_json_value_update_data() == ESP_FAIL);
    CHECK_STR(child()->row[0].text, "No network"); CHECK(child()->row[0].kind == JV_KIND_ERROR);
    g_link = true;
    CHECK(widget_json_value_update_data() == ESP_OK);
    CHECK_STR(child()->row[0].text, "1234.567"); CHECK(child()->row[0].kind == JV_KIND_NUMBER);
}

static void scenario_tls_guard(void)
{
    const kv_t kv[] = { { "label_1", "Power" }, { "url_1", "http://esp.test/sensor/power" }, { "path_1", "value" },
        { "url_2", "https://tls.test/x" }, { "path_2", "v" }, { NULL, NULL } };
    CHECK(run("tls_ok", 400, 300, kv, true) == ESP_OK);
    CHECK_STR(child()->row[0].text, "1234.567"); CHECK_STR(child()->row[1].text, "7");
    /* too little internal RAM for a TLS session: nothing is requested, nothing on the screen changes */
    harness_free_internal = 30000;
    net_reset();
    log_reset();
    CHECK(widget_json_value_update_data() == ESP_FAIL);
    CHECK(g_net.calls == 0);
    CHECK_STR(child()->row[0].text, "1234.567"); CHECK_STR(child()->row[1].text, "7");
    CHECK(strstr(g_log, "postponed") != NULL);
    /* a widget with plain http addresses only does not need it */
    CHECK(run("tls_http_only", 400, 300, (kv_t[]){ { "url_1", "http://esp.test/sensor/power" }, { "path_1", "value" }, { NULL, NULL } }, true) == ESP_OK);
    CHECK(g_net.calls == 1);
    CHECK_STR(child()->row[0].text, "1234.567");
    harness_free_internal = 120000;
}

static void scenario_no_memory(void)
{
    /* the tree of the answer needs memory: too little PSRAM is "No memory" (a transient error: the update asks to be tried again),
     * never "Not JSON", and the next cycle with memory shows the value again */
    const kv_t kv[] = { { "label_1", "Power" }, { "url_1", "http://esp.test/sensor/power" }, { "path_1", "value" }, { NULL, NULL } };
    CHECK(run("memory_ok", 400, 300, kv, true) == ESP_OK);
    CHECK_STR(child()->row[0].text, "1234.567");
    harness_free_psram = 1000;
    log_reset();
    CHECK(widget_json_value_update_data() == ESP_FAIL);
    CHECK_STR(child()->row[0].text, "No memory"); CHECK(child()->row[0].kind == JV_KIND_ERROR);
    CHECK(strstr(g_log, "cannot be read") != NULL);
    harness_free_psram = 8000000;
    CHECK(widget_json_value_update_data() == ESP_OK);
    CHECK_STR(child()->row[0].text, "1234.567");
}

static void scenario_settings(void)
{
    /* an authorization that cannot be sent: nothing is requested */
    const kv_t kv[] = { { "url_1", HA "sensor.temp" }, { "path_1", "state" }, { "authorization", "Bearer x\r\nX-Evil: 1" }, { NULL, NULL } };
    CHECK(run("bad_auth", 400, 300, kv, true) == ESP_OK);
    CHECK(g_net.calls == 0);
    CHECK_STR(child()->row[0].text, "Bad authorization");
    CHECK(strstr(g_log, "X-Evil") == NULL && strstr(g_log, "Bearer") == NULL);

    /* a bad number of decimals is read as "as sent", with one line in the log */
    const kv_t kv2[] = { { "url_1", "http://esp.test/sensor/power" }, { "path_1", "value" }, { "decimals_1", "x" }, { NULL, NULL } };
    CHECK(run("bad_decimals", 400, 300, kv2, true) == ESP_OK);
    CHECK_STR(child()->row[0].text, "1234.567");
    CHECK(strstr(g_log, "decimals") != NULL);

    /* a bad path says so, and is not requested for */
    const kv_t kv3[] = { { "url_1", "http://esp.test/sensor/power" }, { "path_1", "a..b" }, { NULL, NULL } };
    CHECK(run("bad_path", 400, 300, kv3, true) == ESP_OK);
    CHECK(g_net.calls == 0);
    CHECK_STR(child()->row[0].text, "Bad path");

    /* a path to a bool, a null, an object, an array */
    const kv_t kv4[] = {
        { "url_1", "http://esp.test/sensor/power" }, { "path_1", "on" }, { "path_2", "nothing" }, { "label_3", "Whole" }, { "path_3", "" },
        { "label_4", "Name" }, { "path_4", "id" }, { NULL, NULL } };
    CHECK(run("kinds", 400, 300, kv4, true) == ESP_OK);
    CHECK_STR(child()->row[0].text, "OFF"); CHECK(child()->row[0].kind == JV_KIND_BOOL);
    CHECK(child()->row[1].kind == JV_KIND_ABSENT && child()->row[1].text[0] == '\0');   /* null: a dash, not an error */
    CHECK_STR(child()->row[3].text, "sensor-power");
    CHECK(g_net.calls == 1);
    CHECK_STR(child()->row[2].text, "Not a value");                /* the document itself is an object */

    /* a prices document: a number in an array, a half rounded away from zero, a long text that is cut */
    const kv_t kv5[] = { { "url_1", "http://api.test/prices" }, { "label_1", "BTC" }, { "path_1", "$.data[0].price.eur" }, { "unit_1", "EUR" },
        { "decimals_1", "0" }, { "decimals_2", "0" }, { "label_2", "Cheap" }, { "path_2", "data[1].price.eur" }, { "unit_2", "EUR" },
        { "path_3", "long" }, { "label_3", "A label that is much too long for the row" }, { NULL, NULL } };
    CHECK(run("prices", 400, 300, kv5, true) == ESP_OK);
    CHECK_STR(child()->row[0].text, "98235"); CHECK_STR(child()->row[1].text, "2");
    CHECK(strlen(child()->row[2].text) == JV_VALUE_SHOWN && strcmp(child()->row[2].text + 37, "...") == 0);
    CHECK(strlen(child()->row[2].label) <= JV_LABEL_MAX);
}

static void scenario_big_document(void)
{
    /* the largest answer the widget accepts: a document of 64 KB, read on a cJSON tree (about 400 KB of memory for this one) */
    size_t n = 0;
    int k = 0;
    n += (size_t)sprintf(g_big, "{\"items\":[");
    while (n < 64u * 1024u - 120u)
    {
        k++;
        n += (size_t)sprintf(g_big + n, "%s{\"id\":%d,\"name\":\"item number %d\",\"ok\":true}", k > 1 ? "," : "", k, k);
    }
    n += (size_t)sprintf(g_big + n, "],\"last\":\"the end\"}");
    CHECK(n <= 64u * 1024u);
    g_routes[ROUTE_BIG].body_len = n;
    CHECK(strcmp(g_routes[ROUTE_BIG].url, "http://bad.test/json64k") == 0);
    const kv_t kv[] = { { "url_1", "http://bad.test/json64k" }, { "label_1", "End" }, { "path_1", "last" },
        { "label_2", "Item" }, { "path_2", "items[5].name" }, { "path_3", "items[99999].name" }, { NULL, NULL } };
    CHECK(run("big_document", 400, 300, kv, true) == ESP_OK);
    CHECK_STR(child()->row[0].text, "the end"); CHECK_STR(child()->row[1].text, "item number 6");
    CHECK_STR(child()->row[2].text, "Path not found");
    CHECK(g_net.calls == 1);
}

static void scenario_sizes(void)
{
    const kv_t four[] = {
        { "label_1", "Living room" }, { "url_1", HA "sensor.temp" }, { "path_1", "state" }, { "unit_1", "\xC2\xB0" "C" },
        { "label_2", "Humidity" }, { "url_2", HA "sensor.hum" }, { "path_2", "state" }, { "unit_2", "%" },
        { "label_3", "Power" }, { "url_3", "http://esp.test/sensor/power" }, { "path_3", "value" }, { "unit_3", "W" },
        { "label_4", "Kitchen" }, { "url_4", HA "light.kitchen" }, { "path_4", "state" },
        { "decimals_1", "1" }, { "decimals_2", "1" }, { "decimals_3", "1" }, { "decimals_4", "1" }, { "authorization", TOKEN }, { NULL, NULL } };
    const kv_t one[] = { { "label_1", "Living room temperature" }, { "url_1", HA "sensor.temp" }, { "path_1", "state" }, { "unit_1", "\xC2\xB0" "C" },
        { "decimals_1", "1" }, { "decimals_2", "1" }, { "decimals_3", "1" }, { "decimals_4", "1" }, { "authorization", TOKEN }, { NULL, NULL } };
    const kv_t two[] = { { "label_1", "Living room" }, { "url_1", HA "sensor.temp" }, { "path_1", "state" }, { "unit_1", "\xC2\xB0" "C" },
        { "label_2", "Humidity" }, { "url_2", HA "sensor.hum" }, { "path_2", "state" }, { "unit_2", "%" },
        { "decimals_1", "1" }, { "decimals_2", "1" }, { "decimals_3", "1" }, { "decimals_4", "1" }, { "authorization", TOKEN }, { NULL, NULL } };
    CHECK(run("min_four", 256, 160, four, true) == ESP_OK);
    CHECK(run("min_two", 256, 160, two, true) == ESP_OK);
    CHECK(run("one_small", 256, 160, one, true) == ESP_OK);
    CHECK(run("two_default", 400, 300, two, true) == ESP_OK);
    CHECK(run("one_default", 400, 300, one, true) == ESP_OK);
    CHECK(run("four_big", 792, 472, four, true) == ESP_OK);
    CHECK(run("two_big", 792, 472, two, true) == ESP_OK);
    CHECK(run("one_big", 792, 472, one, true) == ESP_OK);
    CHECK(run("four_tall", 320, 464, four, true) == ESP_OK);

    /* a resize redraws the same rows for the new size, without a request */
    CHECK(run("resize_a", 400, 300, four, true) == ESP_OK);
    net_reset();
    g_widget.width = 792;
    g_widget.height = 472;
    CHECK(widget_json_value_update() == ESP_OK);
    settle();
    CHECK(g_net.calls == 0 && child()->rows == 4);
    CHECK_STR(child()->row[0].text, "21.5");
    write_box(g_out, "resize_b", g_widget.pos_x, g_widget.pos_y, 792, 472);

    /* long things in a small box */
    const kv_t longs[] = { { "label_1", "A label that is much too long for the row" }, { "url_1", "http://api.test/prices" },
        { "path_1", "long" }, { "unit_1", "units" }, { "label_2", "Short" }, { "path_2", "data[0].price.eur" },
        { "unit_2", "EUR" }, { NULL, NULL } };
    CHECK(run("long_small", 256, 160, longs, true) == ESP_OK);
    CHECK(run("long_default", 400, 300, longs, true) == ESP_OK);
}


/* ------------------------------------------------------------------ the design (SPEC 8.10) */

static void rows_nominal(json_value_t *c, int n)
{
    static const char *const label[] = { "Living room", "Humidity", "Gold price", "Power" };
    static const char *const text[] = { "21.5", "48", "2340", "1.82" };
    static const char *const unit[] = { "\xC2\xB0" "C", "%", "$", "kW" };
    memset(c, 0, sizeof *c);
    c->rows = (uint8_t)n;
    for (int i = 0; i < n; i++)
    {
        snprintf(c->row[i].label, sizeof c->row[i].label, "%s", label[i]);
        snprintf(c->row[i].text, sizeof c->row[i].text, "%s", text[i]);
        snprintf(c->row[i].unit, sizeof c->row[i].unit, "%s", unit[i]);
        c->row[i].kind = JV_KIND_NUMBER;
    }
}

/* the rule of the step, against the table of the design for five boxes (steps S128 S96 S64 S48 I48 I32 I24 = 0 to 6) */
static void scenario_steps(void)
{
    static const struct { int w, h, step[4]; } t[] = {
        { 256, 160, { 2, 3, 5, 5 } },
        { 320, 200, { 1, 2, 4, 5 } },
        { 400, 300, { 0, 1, 2, 4 } },
        { 480, 320, { 0, 0, 2, 3 } },
        { 704, 464, { 0, 0, 0, 2 } },
    };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
        for (int n = 1; n <= 4; n++)
        {
            json_value_t c;
            rows_nominal(&c, n);
            const int got = widget_json_value_view_step(&c, (uint16_t)t[i].w, (uint16_t)t[i].h);
            g_checks++;
            if (got != t[i].step[n - 1])
            {
                g_failed++;
                printf("FAIL step of %dx%d with %d row(s): %d, the design says %d\n", t[i].w, t[i].h, n, got, t[i].step[n - 1]);
            }
        }
    /* a long number makes the step go down (never a cut number while a smaller step holds it) */
    json_value_t c;
    rows_nominal(&c, 1);
    CHECK(widget_json_value_view_step(&c, 400, 300) == 0);
    snprintf(c.row[0].text, sizeof c.row[0].text, "%s", "123456789");
    CHECK(widget_json_value_view_step(&c, 400, 300) > 0);
    /* the unit is part of the width: 5 digits fit S128 at 400x300 alone, not with "kWh" */
    snprintf(c.row[0].text, sizeof c.row[0].text, "%s", "12345");
    snprintf(c.row[0].unit, sizeof c.row[0].unit, "%s", "kWh");
    CHECK(widget_json_value_view_step(&c, 400, 300) > 0);
    c.row[0].unit[0] = '\0';
    CHECK(widget_json_value_view_step(&c, 400, 300) == 0);
}

#define SPEC_URL "http://spec.test/v"
#define LINE(k, lab, p, u, d) { "label_" #k, lab }, { "path_" #k, p }, { "unit_" #k, u }, { "decimals_" #k, d }

static void scenario_design(void)
{
    const kv_t k1[] = { { "url_1", SPEC_URL }, LINE(1, "Living room", "temp", "\xC2\xB0" "C", "1"), { NULL, NULL } };
    const kv_t k2[] = { { "url_1", SPEC_URL }, LINE(1, "Living room", "temp", "\xC2\xB0" "C", "1"), LINE(2, "Humidity", "hum", "%", "0"), { NULL, NULL } };
    const kv_t k3[] = { { "url_1", SPEC_URL }, LINE(1, "Living room", "temp", "\xC2\xB0" "C", "1"), LINE(2, "Humidity", "hum", "%", "0"),
        LINE(3, "Gold price", "gold", "$", "0"), { NULL, NULL } };
    const kv_t k4[] = { { "url_1", SPEC_URL }, LINE(1, "Living room", "temp", "\xC2\xB0" "C", "1"), LINE(2, "Humidity", "hum", "%", "0"),
        LINE(3, "Gold price", "gold", "$", "0"), LINE(4, "Power", "power", "kW", "2"), { NULL, NULL } };
    const kv_t *sets[4] = { k1, k2, k3, k4 };
    static const char *const dname[4] = { "d1", "d2", "d3", "d4" };
    static const char *const mname[4] = { "min1", "min2", "min3", "min4" };
    static const int dstep[4] = { 0, 1, 2, 4 };
    static const int mstep[4] = { 2, 3, 5, 5 };
    for (int n = 0; n < 4; n++)
    {
        CHECK(run(dname[n], 400, 300, sets[n], true) == ESP_OK);
        CHECK(child()->rows == n + 1 && widget_json_value_view_step(child(), 400, 300) == dstep[n]);
        CHECK_STR(child()->row[0].text, "21.5");
        if (n >= 1) CHECK_STR(child()->row[1].text, "48");
        if (n >= 2) CHECK_STR(child()->row[2].text, "2340");
        if (n >= 3) CHECK_STR(child()->row[3].text, "1.82");
        CHECK(g_net.calls == 1);
        CHECK(run(mname[n], 256, 160, sets[n], true) == ESP_OK);
        CHECK(widget_json_value_view_step(child(), 256, 160) == mstep[n]);
    }

    /* the four natures of a value, in the two boxes; the door is a boolean, the forecast a long text, the last one absent */
    const kv_t cases[] = { { "url_1", SPEC_URL }, LINE(1, "Living room", "temp", "\xC2\xB0" "C", "1"), LINE(2, "Forecast", "forecast", "", "1"),
        LINE(3, "Garage door", "door", "", "1"), LINE(4, "Outdoor", "nothing", "", "1"), { NULL, NULL } };
    CHECK(run("d4_cases", 400, 300, cases, true) == ESP_OK);
    CHECK(child()->row[1].kind == JV_KIND_TEXT && child()->row[2].kind == JV_KIND_BOOL && child()->row[3].kind == JV_KIND_ABSENT);
    CHECK(run("min4_cases", 256, 160, cases, true) == ESP_OK);
    const kv_t bools[] = { { "url_1", SPEC_URL }, LINE(1, "Porch light", "door", "", "1"), LINE(2, "Garage door", "closed", "", "1"), { NULL, NULL } };
    CHECK(run("d2_bool", 400, 300, bools, true) == ESP_OK);
    CHECK_STR(child()->row[0].text, "ON"); CHECK_STR(child()->row[1].text, "OFF");
    /* a number too long for any step is cut like a text, without its unit */
    const kv_t huge[] = { { "url_1", SPEC_URL }, LINE(1, "Counter", "huge", "kWh", "1"), LINE(2, "Humidity", "hum", "%", "0"), { NULL, NULL } };
    CHECK(run("min2_huge", 256, 160, huge, true) == ESP_OK);

    /* before the first answer: the label and "..." (never "Loading...") */
    widget_json_value_erase();
    g_widget.width = 400; g_widget.height = 300;
    set_config(k3);
    CHECK(widget_json_value_draw(g_screen) == ESP_OK);
    settle();
    CHECK(child()->rows == 3 && child()->row[0].kind == JV_KIND_PENDING && strcmp(child()->row[1].text, "...") == 0);
    write_box(g_out, "d3_pending", g_widget.pos_x, g_widget.pos_y, 400, 300);
    g_widget.width = 256; g_widget.height = 160;
    widget_json_value_update();
    settle();
    write_box(g_out, "min3_pending", g_widget.pos_x, g_widget.pos_y, 256, 160);

    /* errors of one row among valid ones (err_a, err_b, err_c of the design) */
    const kv_t err_a[] = { { "url_1", SPEC_URL }, LINE(1, "Living room", "temp", "\xC2\xB0" "C", "1"),
        { "label_2", "Gold price" }, { "url_2", "http://bad.test/401" }, { "path_2", "v" },
        { "label_3", "Power" }, { "url_3", SPEC_URL }, { "path_3", "nowhere" },
        LINE(4, "Humidity", "hum", "%", "0"), { "url_4", SPEC_URL }, { NULL, NULL } };
    const kv_t err_b[] = { { "url_1", "http://bad.test/text" }, { "label_1", "Outdoor" }, { "path_1", "v" },
        { "label_2", "Humidity" }, { "url_2", SPEC_URL }, { "path_2", "hum" }, { "unit_2", "%" }, { "decimals_2", "0" },
        { "label_3", "Forecast" }, { "url_3", "http://bad.test/big" }, { "path_3", "v" },
        { "label_4", "Power" }, { "url_4", SPEC_URL }, { "path_4", "power" }, { "unit_4", "kW" }, { "decimals_4", "2" }, { NULL, NULL } };
    const kv_t err_c[] = { { "label_1", "Living room" }, { "path_1", "temp" },                                  /* no address at all */
        { "label_2", "Humidity" }, { "url_2", "http://bad.test/closed" }, { "path_2", "v" },
        { "label_3", "Gold price" }, { "url_3", SPEC_URL }, { "path_3", "gold" }, { "unit_3", "$" }, { "decimals_3", "0" },
        { "label_4", "Power" }, { "path_4", "power" }, { "unit_4", "kW" }, { "decimals_4", "2" }, { NULL, NULL } };
    const kv_t *errs[3] = { err_a, err_b, err_c };
    static const char *const ename[3] = { "err_a", "err_b", "err_c" };
    for (int i = 0; i < 3; i++)
    {
        char nm[32];
        snprintf(nm, sizeof nm, "d4_%s", ename[i]);
        run(nm, 400, 300, errs[i], true);
        CHECK(child()->rows == 4);
        snprintf(nm, sizeof nm, "min4_%s", ename[i]);
        run(nm, 256, 160, errs[i], true);
    }
    run("d4_err_a", 400, 300, err_a, true);
    CHECK_STR(child()->row[0].text, "21.5"); CHECK_STR(child()->row[1].text, "HTTP 401"); CHECK_STR(child()->row[2].text, "Path not found");
    CHECK_STR(child()->row[3].text, "48");
    run("d4_err_c", 400, 300, err_c, true);
    CHECK_STR(child()->row[0].text, "No address"); CHECK_STR(child()->row[1].text, "No network"); CHECK_STR(child()->row[3].text, "1.82");   /* line 4 reuses the address of line 3 */
}

/* the message of the whole widget: every row says the same thing (or there is one row) */
static void scenario_notices(void)
{
    struct { const char *name; const char *url; const char *path; bool link; } t[] = {
        { "state_nonet", SPEC_URL, "temp", false },
        { "state_http401", "http://bad.test/401", "v", true },
        { "state_notjson", "http://bad.test/text", "v", true },
        { "state_nopath", SPEC_URL, "nowhere", true },
        { "state_toolarge", "http://bad.test/big", "v", true },
    };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
    {
        const kv_t kv[] = { { "label_1", "Living room" }, { "url_1", t[i].url }, { "path_1", t[i].path }, { "label_2", "Humidity" }, { "path_2", t[i].path }, { NULL, NULL } };
        char nm[40];
        snprintf(nm, sizeof nm, "d1_%s", t[i].name);
        run(nm, 400, 300, kv, t[i].link);
        CHECK(child()->rows == 2 && child()->row[0].kind == JV_KIND_ERROR && strcmp(child()->row[0].text, child()->row[1].text) == 0);
        snprintf(nm, sizeof nm, "min1_%s", t[i].name);
        run(nm, 256, 160, kv, t[i].link);
    }
    /* no address: the message with the info icon */
    run("d1_nodata", 400, 300, (kv_t[]){ { NULL, NULL } }, true);
    run("min1_nodata", 256, 160, (kv_t[]){ { NULL, NULL } }, true);
    CHECK(child()->rows == 0);
}

static void scenario_erase(void)
{
    /* erased, not drawn: the functions of the widget do not touch a missing object */
    widget_json_value_erase();
    CHECK(g_widget.lv_obj == NULL && g_widget.child == NULL);
    CHECK(widget_json_value_erase() == ESP_OK);
    CHECK(widget_json_value_update() == ESP_OK);
    CHECK(widget_json_value_update_data() == ESP_FAIL);        /* never drawn: no child, nothing to fill */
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

    scenario_four_lines();
    scenario_same_address();
    scenario_no_token();
    scenario_errors();
    scenario_mixed();
    scenario_no_address();
    scenario_no_network();
    scenario_never_stale();
    scenario_tls_guard();
    scenario_no_memory();
    scenario_settings();
    scenario_big_document();
    scenario_sizes();
    scenario_steps();
    scenario_design();
    scenario_notices();
    scenario_erase();
    printf("json_value widget: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
