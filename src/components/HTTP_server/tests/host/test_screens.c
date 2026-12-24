/* Host test of the screen handlers (scr_active.c, scr_refresh.c, scr_schedule.c) and of http_query.c, compiled as they are: the
 * screen number of a JSON body and of a query string. ESP-IDF, the display and the screen manager are replaced by shim/. */
#include "API_ui.h"
#include "UI.h"
#include "screen_manager.h"
#include "screen_schedule.h"
#include "widget_schedule.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("  FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- the fake server -------------------------------------------------------------------------------------------------- */
static struct { int status; char msg[160]; int errors; } resp;
static char status_line[40];
static const char *body_text;
static display_t display;
static int notifies;
static screen_action_t notified_action;
static int notified_id;
static int saves;

display_t *get_main_display(void) { return &display; }
void notify_screen_manager(screen_action_t a, uint8_t id) { notifies++; notified_action = a; notified_id = id; }
esp_err_t screen_schedule_save(void) { saves++; return ESP_OK; }
esp_err_t widget_schedule_parse_time(const char *t, uint16_t *m)
{
    int h, mi;
    if (sscanf(t, "%d:%d", &h, &mi) != 2 || h < 0 || h > 23 || mi < 0 || mi > 59)
        return ESP_FAIL;
    *m = (uint16_t)(h * 60 + mi);
    return ESP_OK;
}
void widget_schedule_format_time(uint16_t m, char *buf, size_t len) { snprintf(buf, len, "%02d:%02d", m / 60, m % 60); }

int httpd_req_recv(httpd_req_t *r, char *buf, size_t len)
{
    (void)r;
    size_t n = strlen(body_text);
    if (n > len) n = len;
    memcpy(buf, body_text, n);
    return (int)n;
}
esp_err_t httpd_resp_send_err(httpd_req_t *req, httpd_err_code_t error, const char *usr_msg)
{
    (void)req;
    resp.status = (int)error; resp.errors++;
    snprintf(resp.msg, sizeof(resp.msg), "%s", usr_msg ? usr_msg : "");
    return ESP_OK;
}
esp_err_t httpd_resp_set_type(httpd_req_t *r, const char *t) { (void)r; (void)t; return ESP_OK; }
esp_err_t httpd_resp_set_hdr(httpd_req_t *r, const char *f, const char *v) { (void)r; (void)f; (void)v; return ESP_OK; }
esp_err_t httpd_resp_set_status(httpd_req_t *r, const char *s) { (void)r; snprintf(status_line, sizeof(status_line), "%s", s); return ESP_OK; }
esp_err_t httpd_resp_sendstr(httpd_req_t *r, const char *s) { (void)r; (void)s; resp.status = 200; return ESP_OK; }
esp_err_t httpd_resp_send(httpd_req_t *r, const char *b, ssize_t l) { (void)r; (void)b; (void)l; resp.status = 200; return ESP_OK; }
esp_err_t httpd_register_uri_handler(httpd_handle_t h, const httpd_uri_t *u) { (void)h; (void)u; return ESP_OK; }
esp_err_t httpd_unregister_uri_handler(httpd_handle_t h, const char *u, int m) { (void)h; (void)u; (void)m; return ESP_OK; }

/* httpd_req_get_url_query_str() and httpd_query_key_value() as ESP-IDF 6.0.1 documents them: the text is copied and cut to the
 * buffer, and a cut is reported (ESP_ERR_HTTPD_RESULT_TRUNC), no query is ESP_ERR_NOT_FOUND. */
esp_err_t httpd_req_get_url_query_str(httpd_req_t *r, char *buf, size_t len)
{
    const char *q = strchr(r->uri, '?');
    if (q == NULL)
        return ESP_ERR_NOT_FOUND;
    q++;
    size_t n = strcspn(q, "#");
    if (n >= len)
    {
        memcpy(buf, q, len - 1); buf[len - 1] = '\0';
        return ESP_ERR_HTTPD_RESULT_TRUNC;
    }
    memcpy(buf, q, n); buf[n] = '\0';
    return ESP_OK;
}
esp_err_t httpd_query_key_value(const char *qry, const char *key, char *val, size_t size)
{
    size_t klen = strlen(key);
    for (const char *p = qry; *p; )
    {
        const char *end = strchr(p, '&');
        size_t seg = end ? (size_t)(end - p) : strlen(p);
        if (seg > klen && strncmp(p, key, klen) == 0 && p[klen] == '=')
        {
            size_t vlen = seg - klen - 1;
            if (vlen >= size)
            {
                memcpy(val, p + klen + 1, size - 1); val[size - 1] = '\0';
                return ESP_ERR_HTTPD_RESULT_TRUNC;
            }
            memcpy(val, p + klen + 1, vlen); val[vlen] = '\0';
            return ESP_OK;
        }
        if (!end) break;
        p = end + 1;
    }
    return ESP_ERR_NOT_FOUND;
}

static void reset(void)
{
    memset(&resp, 0, sizeof(resp));
    status_line[0] = '\0';
    notifies = saves = 0;
    notified_id = -1;
    memset(&display, 0, sizeof(display));
    display.active_screen = 0;
}

static void post(esp_err_t (*handler)(httpd_req_t *), const char *body)
{
    reset();
    body_text = body;
    httpd_req_t req = { .method = HTTP_POST, .uri = "/x", .content_len = strlen(body) };
    handler(&req);
}

/* ---- POST screens/active and screens/refresh -------------------------------------------------------------------------- */
static void active(const char *body, int status, int expect_id)
{
    post(post_active_screen_handler, body);
    CHECK(resp.status == status, "active %s: status %d (wanted %d) '%s'", body, resp.status, status, resp.msg);
    if (expect_id >= 0)
        CHECK(notifies == 1 && notified_id == expect_id && notified_action == SCREEN_ACTION_DRAW_ONLY, "active %s: asked for screen %d (got %d, %d times)", body, expect_id, notified_id, notifies);
    else
        CHECK(notifies == 0, "active %s: nothing asked of the screen manager", body);
}

static void test_active(void)
{
    active("{\"screen_id\":1}", 200, 1);
    active("{\"screen_id\":2}", 200, 2);
    active("{\"screen_id\":1.0}", 200, 1);
    active("{\"screen_id\":0}", 200, -1);              /* already the active one: unchanged answer, no request */
    active("{\"screen_id\":257}", 400, -1);            /* screen 1 before */
    active("{\"screen_id\":256}", 400, -1);            /* screen 0 */
    active("{\"screen_id\":513}", 400, -1);
    active("{\"screen_id\":-255}", 400, -1);
    active("{\"screen_id\":1.5}", 400, -1);            /* screen 1 */
    active("{\"screen_id\":3}", 400, -1);
    active("{\"screen_id\":-1}", 400, -1);
    active("{\"screen_id\":1e300}", 400, -1);
    active("{\"screen_id\":4294967297}", 400, -1);
    active("{\"screen_id\":\"1\"}", 400, -1);
    active("{\"screen_id\":null}", 400, -1);
    active("{}", 400, -1);
    active("not json", 400, -1);
    active("", 400, -1);
    /* valid JSON nested 21 levels (the buffer of the handler holds 63 bytes): refused before cJSON recurses */
    char deep[80];
    strcpy(deep, "{\"screen_id\":1,\"x\":");
    memset(deep + strlen(deep), '[', 20);
    memset(deep + strlen(deep), ']', 20);
    strcat(deep, "}");
    active(deep, 400, -1);
    active("{\"screen_id\":1,\"x\":[[[[[[[[[[[[[]]]]]]]]]]]]]}", 200, 1);     /* 14 levels deep: passes */
}

static void refresh(const char *body, int active_screen, int status, int expect_id)
{
    reset();
    display.active_screen = (uint8_t)active_screen;
    body_text = body;
    httpd_req_t req = { .method = HTTP_POST, .uri = "/x", .content_len = strlen(body) };
    post_refresh_screen_handler(&req);
    CHECK(resp.status == status, "refresh %s: status %d (wanted %d)", body, resp.status, status);
    if (expect_id >= 0)
        CHECK(notifies == 1 && notified_id == expect_id && notified_action == SCREEN_ACTION_SHOW, "refresh %s: asked to show %d (got %d)", body, expect_id, notified_id);
    else
        CHECK(notifies == 0, "refresh %s: nothing asked", body);
}

static void test_refresh(void)
{
    refresh("{\"screen_id\":1}", 1, 200, 1);
    refresh("{\"screen_id\":1}", 0, 200, -1);          /* not the active one: "inactive", as before */
    refresh("{\"screen_id\":257}", 1, 400, -1);
    refresh("{\"screen_id\":256}", 0, 400, -1);
    refresh("{\"screen_id\":1.5}", 1, 400, -1);
    refresh("{\"screen_id\":-255}", 1, 400, -1);
    refresh("{\"screen_id\":\"x\"}", 1, 400, -1);
}

/* ---- POST screens/schedule: a bad entry is skipped as before, it no longer lands on another screen -------------------------- */
static void test_schedule(void)
{
    post(post_screen_schedule_handler, "[{\"screen_id\":1,\"start\":\"08:00\",\"end\":\"18:00\"}]");
    CHECK(resp.status == 200 && saves == 1, "schedule: status %d, saved %d", resp.status, saves);
    CHECK(display.screen[1].schedule_start == 480 && display.screen[1].schedule_end == 1080, "screen 1 set");
    CHECK(display.screen[0].schedule_end == SCREEN_SCHEDULE_DISABLED && display.screen[2].schedule_end == SCREEN_SCHEDULE_DISABLED, "the others disabled");

    post(post_screen_schedule_handler, "[{\"screen_id\":257,\"start\":\"08:00\",\"end\":\"18:00\"}]");
    CHECK(resp.status == 200, "257: still 200 (a bad entry is skipped)");
    CHECK(display.screen[1].schedule_end == SCREEN_SCHEDULE_DISABLED, "257 did not set screen 1 (it did)");
    post(post_screen_schedule_handler, "[{\"screen_id\":1.5,\"start\":\"08:00\",\"end\":\"18:00\"}]");
    CHECK(display.screen[1].schedule_end == SCREEN_SCHEDULE_DISABLED, "1.5 did not set screen 1 (it did)");
    post(post_screen_schedule_handler, "[{\"screen_id\":-255,\"start\":\"08:00\",\"end\":\"18:00\"}]");
    CHECK(display.screen[1].schedule_end == SCREEN_SCHEDULE_DISABLED, "-255 did not set screen 1 (it did)");
    post(post_screen_schedule_handler, "[{\"screen_id\":2,\"start\":\"08:00\",\"end\":\"18:00\"},{\"screen_id\":300,\"start\":\"01:00\",\"end\":\"02:00\"}]");
    CHECK(display.screen[2].schedule_start == 480 && display.screen[0].schedule_end == SCREEN_SCHEDULE_DISABLED, "the good entry kept, the bad one skipped");
    char deep[256];
    memset(deep, '[', 100); deep[100] = '1'; memset(deep + 101, ']', 100); deep[201] = '\0';
    post(post_screen_schedule_handler, deep);
    CHECK(resp.status == 400, "a valid array nested 100 levels: 400 (%d)", resp.status);
    post(post_screen_schedule_handler, "{\"screen_id\":1}");
    CHECK(resp.status == 400, "not an array: 400");
}

#ifndef OLD_TREE
/* ---- the query string of PUT widgets and GET layout --------------------------------------------------------------------------- */
static void query(const char *uri, int expect_ok, int expect_id)
{
    reset();
    httpd_req_t req = { .method = HTTP_GET, .uri = uri };
    uint8_t id = 77;
    esp_err_t err = http_query_screen_id(&req, &id);
    CHECK((err == ESP_OK) == (expect_ok != 0), "%s: %s", uri, err == ESP_OK ? "accepted" : "refused");
    if (expect_ok)
        CHECK(id == expect_id && resp.errors == 0, "%s: screen %d (wanted %d)", uri, id, expect_id);
    else
        CHECK(resp.status == 400 && resp.errors == 1 && strstr(resp.msg, "Invalid screen query") != NULL, "%s: one 400 (%d, '%s')", uri, resp.status, resp.msg);
}

static void test_query(void)
{
    query("/api/ui/screens/layout", 1, 0);                  /* no query: screen 0, as always */
    query("/api/ui/screens/layout?", 1, 0);
    query("/api/ui/screens/layout?screen=0", 1, 0);
    query("/api/ui/screens/layout?screen=1", 1, 1);
    query("/api/ui/screens/layout?screen=2", 1, 2);
    query("/api/ui/screens/layout?x=1&screen=2", 1, 2);
    query("/api/ui/screens/layout?screen=2&x=1", 1, 2);
    query("/api/ui/screens/layout?x=1", 1, 0);              /* another key: screen 0, as always */
    query("/api/ui/screens/layout?screens=2", 1, 0);
    query("/api/ui/screens/layout?screen=3", 0, 0);
    query("/api/ui/screens/layout?screen=256", 0, 0);       /* screen 0 before */
    query("/api/ui/screens/layout?screen=-254", 0, 0);      /* screen 2 before */
    query("/api/ui/screens/layout?screen=+1", 0, 0);
    query("/api/ui/screens/layout?screen=", 0, 0);
    query("/api/ui/screens/layout?screen=abc", 0, 0);
    query("/api/ui/screens/layout?screen=1.5", 0, 0);
    query("/api/ui/screens/layout?screen=0x1", 0, 0);
    query("/api/ui/screens/layout?screen=99999999999999999999", 0, 0);     /* 20 characters: did not fit, was ignored */
    query("/api/ui/screens/layout?screen=1234567890123456", 0, 0);         /* 16 characters: the buffer */
    query("/api/ui/screens/layout?screen=000000000000001", 0, 0);         /* 15 characters, 15 digits */
    char long_query[200];
    snprintf(long_query, sizeof(long_query), "/api/ui/screens/layout?%.*s&screen=2", 70, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    query(long_query, 0, 0);                                 /* `screen` is in the part that was cut: refused, not guessed */
    snprintf(long_query, sizeof(long_query), "/api/ui/screens/layout?screen=2&%.*s", 70, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    query(long_query, 0, 0);                                 /* a long query is refused even when screen came first: it is cut */
    query("/api/ui/screens/layout?screen=1#frag", 1, 1);
}

#endif

int main(void)
{
    test_active();
    test_refresh();
    test_schedule();
#ifndef OLD_TREE
    test_query();
#endif
    printf("test_screens: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
