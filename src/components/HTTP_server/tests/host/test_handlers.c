/* Host test of the Wi-Fi handlers of the HTTP server, compiled as they are against the shims of shim/ (no ESP-IDF): the real
 * wifi_credentials.c, wifi_switch.c, read_http_request_content.c, json_limits.c and cJSON. The test is the client (a body that
 * arrives in pieces, stops, or never comes) and the server side of httpd_*: it records what the handler answered.
 *
 *   ./test_handlers            every case, in this process (what run.sh does)
 *   ./test_handlers <case>     one case, so that a crash kills only it (what replay-old.sh does against the old handlers)
 *
 * Built with -fsanitize=address,undefined: a NULL strncpy() or nvs_set_str(NULL), a body that is not freed, an overflow, all
 * stop the run. Exit status 0 = every check passed. */
#include "API_system.h"
#include "wifi_switch.h"

#include <stdint.h>
#include <unistd.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("  FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- the fake client ---------------------------------------------------------------------------------------------------- */
typedef struct
{
    const char  *data;
    size_t      len;            /* bytes the client really has */
    size_t      pos;
    size_t      chunk;          /* bytes it hands over per httpd_req_recv() */
    size_t      stall_at;       /* it goes silent once this many bytes were read */
    size_t      close_at;       /* it closes the connection once this many bytes were read (recv returns 0) */
    int         lag;            /* timeouts that come before every chunk (a slow client) */
    int         lag_left;
    long        timeouts;       /* HTTPD_SOCK_ERR_TIMEOUT returned so far */
    long        calls;          /* httpd_req_recv() calls so far */
} client_t;

#define STALL_LIMIT 20000       /* a reader that is still waiting after that many timeouts never gives up */

/* the clock of the reader: 5 s per timeout, like the receive timeout of the socket, 1 ms per chunk */
static int64_t vclock_us;
int64_t esp_timer_get_time(void) { return vclock_us; }

int httpd_req_recv(httpd_req_t *r, char *buf, size_t n)
{
    client_t *c = r->aux;
    c->calls++;
    if (c->pos >= c->close_at)
        return 0;
    size_t avail = c->len - c->pos;
    if (c->pos >= c->stall_at || avail == 0 || c->lag_left > 0)
    {
        if (c->lag_left > 0)
            c->lag_left--;
        if (++c->timeouts > STALL_LIMIT)
        {
            printf("  STALL: the reader waited for %d timeouts and never gave up\n", STALL_LIMIT);
            fflush(stdout);
            _exit(3);
        }
        vclock_us += 5000 * 1000;
        return HTTPD_SOCK_ERR_TIMEOUT;
    }
    size_t k = n < avail ? n : avail;
    if (k > c->chunk)
        k = c->chunk;
    if (k > c->stall_at - c->pos)
        k = c->stall_at - c->pos;
    memcpy(buf, c->data + c->pos, k);
    c->pos += k;
    c->lag_left = c->lag;
    vclock_us += 1000;
    return (int)k;
}

/* ---- the answers the handler gave -------------------------------------------------------------------------------------- */
static struct { int status; char msg[160]; int errors; int sent; } resp;
static char status_line[40];
static size_t allocs_max;       /* the largest calloc() size of the reader */

void *shim_calloc(size_t n, size_t size)
{
    if (n * size > allocs_max)
        allocs_max = n * size;
    return (calloc)(n, size);
}

esp_err_t httpd_resp_send_err(httpd_req_t *req, httpd_err_code_t error, const char *usr_msg)
{
    (void)req;
    resp.status = (int)error;
    resp.errors++;
    snprintf(resp.msg, sizeof(resp.msg), "%s", usr_msg ? usr_msg : "");
    return ESP_OK;
}
esp_err_t httpd_resp_set_type(httpd_req_t *r, const char *type) { (void)r; (void)type; return ESP_OK; }
esp_err_t httpd_resp_set_hdr(httpd_req_t *r, const char *f, const char *v) { (void)r; (void)f; (void)v; return ESP_OK; }
esp_err_t httpd_resp_set_status(httpd_req_t *r, const char *status) { (void)r; snprintf(status_line, sizeof(status_line), "%s", status); return ESP_OK; }
esp_err_t httpd_resp_sendstr(httpd_req_t *r, const char *str) { (void)r; (void)str; resp.status = status_line[0] ? atoi(status_line) : 200; resp.sent++; return ESP_OK; }
esp_err_t httpd_resp_send(httpd_req_t *r, const char *buf, ssize_t len) { (void)r; (void)buf; (void)len; resp.status = status_line[0] ? atoi(status_line) : 200; resp.sent++; return ESP_OK; }
esp_err_t httpd_register_uri_handler(httpd_handle_t h, const httpd_uri_t *u) { (void)h; (void)u; return ESP_OK; }
esp_err_t httpd_unregister_uri_handler(httpd_handle_t h, const char *u, int m) { (void)h; (void)u; (void)m; return ESP_OK; }

/* ---- what the handlers hand over ---------------------------------------------------------------------------------------- */
static int nvs_calls;
static char nvs_ssid[200], nvs_pass[200];
static int queue_pushes;
static wifi_switch_request_t queued;

esp_err_t nvs_wifi_write_credential(char *ssid, char *password)
{
    /* nvs_set_str(handle, key, NULL) is what panicked the board (LoadProhibited, nvs_wifi.c:22): a crash here too. */
    if (ssid == NULL || password == NULL)
    {
        printf("  CRASH: nvs_set_str() called with a NULL %s\n", ssid == NULL ? "ssid" : "password");
        fflush(stdout);
        _exit(4);
    }
    nvs_calls++;
    snprintf(nvs_ssid, sizeof(nvs_ssid), "%s", ssid);
    snprintf(nvs_pass, sizeof(nvs_pass), "%s", password);
    return ESP_OK;
}

esp_err_t push_wifi_switch_queue(wifi_switch_request_t req)
{
    queue_pushes++;
    queued = req;
    return ESP_OK;
}

/* ---- one request --------------------------------------------------------------------------------------------------------- */
static void reset(void)
{
    memset(&resp, 0, sizeof(resp));
    status_line[0] = '\0';
    nvs_calls = 0;
    nvs_ssid[0] = nvs_pass[0] = '\0';
    queue_pushes = 0;
    memset(&queued, 0, sizeof(queued));
    allocs_max = 0;
    vclock_us = 0;
}

/* `announced` 0: Content-Length is the length of the body. `stall_at` SIZE_MAX: the client sends everything. */
static client_t run_with(esp_err_t (*handler)(httpd_req_t *), const char *uri, const char *body, size_t announced, client_t c)
{
    reset();
    c.data = body;
    c.len = strlen(body);
    c.lag_left = c.lag;
    httpd_req_t req = { .method = HTTP_POST, .uri = uri, .content_len = announced ? announced : c.len, .aux = &c };
    handler(&req);
    return c;
}

static client_t run(esp_err_t (*handler)(httpd_req_t *), const char *uri, const char *body, size_t announced, size_t stall_at)
{
    client_t c = { .chunk = 700, .stall_at = stall_at, .close_at = SIZE_MAX };
    return run_with(handler, uri, body, announced, c);
}

static char *nested(const char *prefix, int levels, const char *suffix)
{
    size_t n = strlen(prefix) + 2 * (size_t)levels + strlen(suffix) + 1;
    char *s = malloc(n);
    char *p = s;
    p += sprintf(p, "%s", prefix);
    for (int i = 0; i < levels; i++) *p++ = '[';
    for (int i = 0; i < levels; i++) *p++ = ']';
    sprintf(p, "%s", suffix);
    return s;
}

#define CRED "/api/system/wifi/credentials"
#define SWITCH "/api/system/wifi/switch"

#ifdef OLD_TREE         /* the same numbers against the old handlers: they have none of these limits */
#define HTTP_BODY_MAX_SMALL         1024
#define HTTP_BODY_TIMEOUTS_MAX      3
#define HTTP_BODY_DEADLINE_MS       30000
#endif

/* `json` followed by spaces, `total` bytes in all */
static char *padded(const char *json, size_t total)
{
    char *s = malloc(total + 1);
    size_t n = strlen(json);
    memcpy(s, json, n);
    memset(s + n, ' ', total - n);
    s[total] = '\0';
    return s;
}

/* ---- the cases ---------------------------------------------------------------------------------------------------------- */
static void cred_ok(void)
{
    run(wifi_credentials_post_handler, CRED, "{\"ssid\":\"home\",\"password\":\"secret123\"}", 0, SIZE_MAX);
    CHECK(resp.status == 200, "status %d", resp.status);
    CHECK(nvs_calls == 1 && strcmp(nvs_ssid, "home") == 0 && strcmp(nvs_pass, "secret123") == 0, "stored '%s' '%s'", nvs_ssid, nvs_pass);
}
static void cred_ssid_number(void)
{
    run(wifi_credentials_post_handler, CRED, "{\"ssid\":5,\"password\":\"x\"}", 0, SIZE_MAX);
    CHECK(resp.status == 400, "status %d", resp.status);
    CHECK(nvs_calls == 0, "nothing may be stored");
}
static void cred_pass_null(void)
{
    run(wifi_credentials_post_handler, CRED, "{\"ssid\":\"a\",\"password\":null}", 0, SIZE_MAX);
    CHECK(resp.status == 400 && nvs_calls == 0, "status %d, stored %d", resp.status, nvs_calls);
}
static void cred_ssid_object(void)
{
    run(wifi_credentials_post_handler, CRED, "{\"ssid\":{\"a\":1},\"password\":\"x\"}", 0, SIZE_MAX);
    CHECK(resp.status == 400 && nvs_calls == 0, "status %d, stored %d", resp.status, nvs_calls);
}
static void cred_both_numbers(void)
{
    run(wifi_credentials_post_handler, CRED, "{\"ssid\":1,\"password\":2}", 0, SIZE_MAX);
    CHECK(resp.status == 400 && nvs_calls == 0, "status %d, stored %d", resp.status, nvs_calls);
}
static void cred_missing(void)
{
    run(wifi_credentials_post_handler, CRED, "{\"ssid\":\"a\"}", 0, SIZE_MAX);
    CHECK(resp.status == 400 && nvs_calls == 0, "status %d, stored %d", resp.status, nvs_calls);
    run(wifi_credentials_post_handler, CRED, "not json", 0, SIZE_MAX);
    CHECK(resp.status == 400 && nvs_calls == 0, "status %d, stored %d", resp.status, nvs_calls);
}
static void cred_deep(void)
{
    /* valid JSON, right strings, one key nested far too deep: refused before cJSON recurses */
    char *body = nested("{\"ssid\":\"a\",\"password\":\"b\",\"x\":", 200, "}");
    run(wifi_credentials_post_handler, CRED, body, 0, SIZE_MAX);
    CHECK(resp.status == 400 && nvs_calls == 0, "status %d, stored %d", resp.status, nvs_calls);
    free(body);
    /* the limit itself: JSON_DEPTH_MAX open levels pass */
    body = nested("{\"ssid\":\"a\",\"password\":\"b\",\"x\":", 15, "}");
    run(wifi_credentials_post_handler, CRED, body, 0, SIZE_MAX);
    CHECK(resp.status == 200 && nvs_calls == 1, "15 nested levels + the object: status %d, stored %d", resp.status, nvs_calls);
    free(body);
}

static void switch_ok(void)
{
    run(wifi_switch_post_handler, SWITCH, "{\"ssid\":\"home\",\"password\":\"secret123\"}", 0, SIZE_MAX);
    CHECK(resp.status == 202, "status %d", resp.status);
    CHECK(queue_pushes == 1 && strcmp(queued.ssid, "home") == 0 && strcmp(queued.pass, "secret123") == 0, "queued '%s' '%s'", queued.ssid, queued.pass);
}
static void switch_ssid_number(void)
{
    run(wifi_switch_post_handler, SWITCH, "{\"ssid\":1,\"password\":2}", 0, SIZE_MAX);
    CHECK(resp.status == 400 && queue_pushes == 0, "status %d, queued %d", resp.status, queue_pushes);
}
static void switch_pass_array(void)
{
    run(wifi_switch_post_handler, SWITCH, "{\"ssid\":\"a\",\"password\":[\"b\"]}", 0, SIZE_MAX);
    CHECK(resp.status == 400 && queue_pushes == 0, "status %d, queued %d", resp.status, queue_pushes);
}
static void switch_missing(void)
{
    run(wifi_switch_post_handler, SWITCH, "{\"ssid\":\"a\"}", 0, SIZE_MAX);
    CHECK(resp.status == 400 && queue_pushes == 0, "status %d, queued %d", resp.status, queue_pushes);
}
static void switch_deep(void)
{
    char *body = nested("{\"ssid\":\"a\",\"password\":\"b\",\"x\":", 200, "}");
    run(wifi_switch_post_handler, SWITCH, body, 0, SIZE_MAX);
    CHECK(resp.status == 400 && queue_pushes == 0, "status %d, queued %d", resp.status, queue_pushes);
    free(body);
}

/* ---- #35: the length of the SSID and of the password -------------------------------------------------------------------- */
static char *wifi_body(size_t ssid_len, size_t pass_len)
{
    char *b = malloc(ssid_len + pass_len + 64);
    int n = sprintf(b, "{\"ssid\":\"");
    memset(b + n, 's', ssid_len); n += (int)ssid_len;
    n += sprintf(b + n, "\",\"password\":\"");
    memset(b + n, 'p', pass_len); n += (int)pass_len;
    sprintf(b + n, "\"}");
    return b;
}
static void cred_longest_valid(void)
{
    char *b = wifi_body(32, 64);
    run(wifi_credentials_post_handler, CRED, b, 0, SIZE_MAX);
    CHECK(resp.status == 200 && nvs_calls == 1, "32 + 64 bytes: status %d, stored %d", resp.status, nvs_calls);
    CHECK(strlen(nvs_ssid) == 32 && strlen(nvs_pass) == 64, "stored whole: %zu + %zu", strlen(nvs_ssid), strlen(nvs_pass));
    free(b);
}
static void cred_ssid_33(void)
{
    char *b = wifi_body(33, 8);
    run(wifi_credentials_post_handler, CRED, b, 0, SIZE_MAX);
    CHECK(resp.status == 400 && nvs_calls == 0, "33 byte ssid: status %d, stored %d", resp.status, nvs_calls);
    CHECK(strstr(resp.msg, "ssid") != NULL, "the answer names the ssid: '%s'", resp.msg);
    free(b);
}
static void cred_pass_65(void)
{
    char *b = wifi_body(5, 65);
    run(wifi_credentials_post_handler, CRED, b, 0, SIZE_MAX);
    CHECK(resp.status == 400 && nvs_calls == 0, "65 byte password: status %d, stored %d", resp.status, nvs_calls);
    CHECK(strstr(resp.msg, "password") != NULL, "the answer names the password: '%s'", resp.msg);
    free(b);
}
static void cred_empty_still_accepted(void)
{
    /* not part of this change: an empty ssid or password was accepted before and still is */
    run(wifi_credentials_post_handler, CRED, "{\"ssid\":\"\",\"password\":\"\"}", 0, SIZE_MAX);
    CHECK(resp.status == 200 && nvs_calls == 1, "empty values: status %d, stored %d", resp.status, nvs_calls);
}
static void switch_longest_valid(void)
{
    char *b = wifi_body(32, 64);
    run(wifi_switch_post_handler, SWITCH, b, 0, SIZE_MAX);
    CHECK(resp.status == 202 && queue_pushes == 1, "32 + 64 bytes: status %d, queued %d", resp.status, queue_pushes);
    CHECK(strlen(queued.ssid) == 32 && strlen(queued.pass) == 64, "queued whole: %zu + %zu", strlen(queued.ssid), strlen(queued.pass));
    free(b);
}
static void switch_ssid_33(void)
{
    char *b = wifi_body(33, 8);
    run(wifi_switch_post_handler, SWITCH, b, 0, SIZE_MAX);
    CHECK(resp.status == 400 && queue_pushes == 0, "33 byte ssid: status %d, queued %d (it was cut to 32 and queued)", resp.status, queue_pushes);
    free(b);
}
static void switch_pass_65(void)
{
    char *b = wifi_body(5, 65);
    run(wifi_switch_post_handler, SWITCH, b, 0, SIZE_MAX);
    CHECK(resp.status == 400 && queue_pushes == 0, "65 byte password: status %d, queued %d (it was cut to 64 and queued)", resp.status, queue_pushes);
    free(b);
}

/* ---- #33: the body: its size, a client that stalls, memory ----------------------------------------------------------------- */
static void body_too_large(void)
{
    const char *valid = "{\"ssid\":\"a\",\"password\":\"b\"}";
    /* one byte over the cap: refused from the Content-Length alone, nothing allocated, nothing read */
    char *body = padded(valid, HTTP_BODY_MAX_SMALL + 1);
    client_t c = run(wifi_credentials_post_handler, CRED, body, 0, SIZE_MAX);
    CHECK(resp.status == 400, "credentials: status %d", resp.status);
    CHECK(nvs_calls == 0, "credentials: stored");
    CHECK(allocs_max == 0, "credentials: %zu bytes allocated for a refused body", allocs_max);
    CHECK(c.calls == 0, "credentials: the body was read");
    c = run(wifi_switch_post_handler, SWITCH, body, 0, SIZE_MAX);
    CHECK(resp.status == 400 && queue_pushes == 0, "switch: status %d, queued %d", resp.status, queue_pushes);
    CHECK(allocs_max == 0 && c.calls == 0, "switch: %zu bytes allocated, %ld reads", allocs_max, c.calls);
    free(body);
}
static void body_huge_announce(void)
{
    /* Content-Length of 2 GB, a few bytes behind it: the answer is immediate */
    client_t c = run(wifi_credentials_post_handler, CRED, "{\"ssid\":", 0x7fffffff, SIZE_MAX);
    CHECK(resp.status == 400, "status %d", resp.status);
    CHECK(allocs_max == 0 && c.calls == 0, "%zu bytes allocated, %ld reads", allocs_max, c.calls);
    c = run(wifi_switch_post_handler, SWITCH, "{\"ssid\":", (size_t)0xffffffffu, SIZE_MAX);
    CHECK(resp.status == 400 && allocs_max == 0 && c.calls == 0, "4 GB - 1: status %d, %zu bytes, %ld reads", resp.status, allocs_max, c.calls);
}
static void body_at_cap(void)
{
    char *body = padded("{\"ssid\":\"home\",\"password\":\"secret123\"}", HTTP_BODY_MAX_SMALL);
    run(wifi_credentials_post_handler, CRED, body, 0, SIZE_MAX);
    CHECK(resp.status == 200 && nvs_calls == 1, "a body of exactly the cap: status %d, stored %d", resp.status, nvs_calls);
    run(wifi_switch_post_handler, SWITCH, body, 0, SIZE_MAX);
    CHECK(resp.status == 202 && queue_pushes == 1, "switch, same body: status %d, queued %d", resp.status, queue_pushes);
    free(body);
}
static void body_empty(void)
{
    run(wifi_credentials_post_handler, CRED, "", 0, SIZE_MAX);
    CHECK(resp.status == 400 && nvs_calls == 0, "status %d", resp.status);
    run(wifi_switch_post_handler, SWITCH, "", 0, SIZE_MAX);
    CHECK(resp.status == 400 && queue_pushes == 0, "status %d", resp.status);
}
static void body_stall(void)
{
    /* Content-Length 100, 10 bytes, then silence: the request is given up after HTTP_BODY_TIMEOUTS_MAX timeouts */
    client_t c = run(wifi_credentials_post_handler, CRED, "{\"ssid\":\"a", 100, SIZE_MAX);
    CHECK(resp.status == 408, "credentials: status %d", resp.status);
    CHECK(c.timeouts == HTTP_BODY_TIMEOUTS_MAX, "credentials: %ld timeouts waited, expected %d", c.timeouts, HTTP_BODY_TIMEOUTS_MAX);
    CHECK(nvs_calls == 0, "credentials: stored");
    c = run(wifi_switch_post_handler, SWITCH, "{\"ssid\":\"a", 100, SIZE_MAX);
    CHECK(resp.status == 408 && queue_pushes == 0, "switch: status %d", resp.status);
    CHECK(c.timeouts == HTTP_BODY_TIMEOUTS_MAX, "switch: %ld timeouts waited", c.timeouts);
    /* nothing at all after the headers */
    c = run(wifi_credentials_post_handler, CRED, "", 50, SIZE_MAX);
    CHECK(resp.status == 408 && c.timeouts == HTTP_BODY_TIMEOUTS_MAX, "no byte: status %d, %ld timeouts", resp.status, c.timeouts);
}
static void body_slow_but_alive(void)
{
    /* a timeout before every chunk of 10 bytes (5 s each, 20 s in all): the count starts again at every byte, no deadline hit */
    client_t c = { .chunk = 10, .stall_at = SIZE_MAX, .close_at = SIZE_MAX, .lag = 1 };
    run_with(wifi_credentials_post_handler, CRED, "{\"ssid\":\"home\",\"password\":\"secret123\"}", 0, c);
    CHECK(resp.status == 200 && nvs_calls == 1, "status %d, stored %d", resp.status, nvs_calls);
    /* two timeouts in a row before every chunk are still under the limit of three */
    c.lag = HTTP_BODY_TIMEOUTS_MAX - 1;
    c.chunk = 19;
    run_with(wifi_credentials_post_handler, CRED, "{\"ssid\":\"home\",\"password\":\"secret123\"}", 0, c);
    CHECK(resp.status == 200 && nvs_calls == 1, "2 timeouts in a row: status %d, stored %d", resp.status, nvs_calls);
}
static void body_deadline(void)
{
    /* one byte every 10 s never times out three times in a row, but the body is given up after HTTP_BODY_DEADLINE_MS */
    client_t c = { .chunk = 1, .stall_at = SIZE_MAX, .close_at = SIZE_MAX, .lag = HTTP_BODY_TIMEOUTS_MAX - 1 };
    c = run_with(wifi_credentials_post_handler, CRED, "{\"ssid\":\"home\",\"password\":\"secret123\"}", 0, c);
    CHECK(resp.status == 408, "status %d", resp.status);
    CHECK(c.pos < c.len && c.timeouts <= 2 * (HTTP_BODY_DEADLINE_MS / 5000 + 1), "read %zu of %zu bytes, %ld timeouts", c.pos, c.len, c.timeouts);
    CHECK(nvs_calls == 0, "stored");
}
static void body_broken(void)
{
    client_t c = { .chunk = 10, .stall_at = SIZE_MAX, .close_at = 10 };
    run_with(wifi_credentials_post_handler, CRED, "{\"ssid\":\"home\",\"password\":\"secret123\"}", 0, c);
    CHECK(resp.status == 500 && nvs_calls == 0, "status %d, stored %d", resp.status, nvs_calls);
}
static void body_no_leak(void)
{
    /* every way out of both handlers: LeakSanitizer reports a body or a tree that is not freed */
    const char *bodies[] = {
        "{\"ssid\":\"a\",\"password\":\"b\"}", "{\"ssid\":1,\"password\":2}", "{\"ssid\":\"a\"}", "not json", "", "[]", "{",
        "{\"ssid\":\"a\",\"password\":\"b\",\"x\":[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]}",
    };
    for (size_t i = 0; i < sizeof(bodies) / sizeof(bodies[0]); i++)
    {
        run(wifi_credentials_post_handler, CRED, bodies[i], 0, SIZE_MAX);
        run(wifi_switch_post_handler, SWITCH, bodies[i], 0, SIZE_MAX);
    }
    for (int i = 0; i < 20; i++)        /* the audit's H10: 20 requests of 20 KB */
    {
        char *big = padded("{", 20000);
        run(wifi_credentials_post_handler, CRED, big, 20000, SIZE_MAX);
        free(big);
    }
}
#ifndef OLD_TREE
static void reader_limits(void)
{
    char *content = (char *)0x1;
    client_t c = { .chunk = 4, .stall_at = SIZE_MAX, .close_at = SIZE_MAX };
    reset();
    c.data = "0123456789"; c.len = 10;
    httpd_req_t req = { .method = HTTP_POST, .uri = "/x", .content_len = 10, .aux = &c };
    CHECK(read_http_request_content(&req, &content, 10) == ESP_OK && content && strcmp(content, "0123456789") == 0, "content_len == max passes");
    free(content);
    c.pos = 0;
    req.content_len = 11;
    CHECK(read_http_request_content(&req, &content, 10) == ESP_FAIL && content == NULL && resp.status == 400, "max + 1 is refused, content NULL");
    reset(); c.pos = 0;
    req.content_len = 0;
    CHECK(read_http_request_content(&req, &content, 10) == ESP_OK && content && content[0] == '\0', "an empty body gives \"\"");
    free(content);
    CHECK(read_http_request_content(NULL, &content, 10) == ESP_FAIL, "NULL request");
    CHECK(read_http_request_content(&req, NULL, 10) == ESP_FAIL, "NULL content");
    reset(); c.pos = 0;
    req.content_len = SIZE_MAX;
    CHECK(read_http_request_content(&req, &content, 10) == ESP_FAIL && allocs_max == 0, "SIZE_MAX: refused before the +1 can wrap to 0");
}
#endif

static const struct { const char *name; void (*fn)(void); } cases[] = {
    { "cred_ok", cred_ok }, { "cred_ssid_number", cred_ssid_number }, { "cred_pass_null", cred_pass_null },
    { "cred_ssid_object", cred_ssid_object }, { "cred_both_numbers", cred_both_numbers }, { "cred_missing", cred_missing },
    { "cred_deep", cred_deep },
    { "switch_ok", switch_ok }, { "switch_ssid_number", switch_ssid_number }, { "switch_pass_array", switch_pass_array },
    { "switch_missing", switch_missing }, { "switch_deep", switch_deep },
    { "cred_longest_valid", cred_longest_valid }, { "cred_ssid_33", cred_ssid_33 }, { "cred_pass_65", cred_pass_65 },
    { "cred_empty_still_accepted", cred_empty_still_accepted }, { "switch_longest_valid", switch_longest_valid },
    { "switch_ssid_33", switch_ssid_33 }, { "switch_pass_65", switch_pass_65 },
    { "body_too_large", body_too_large }, { "body_huge_announce", body_huge_announce }, { "body_at_cap", body_at_cap },
    { "body_empty", body_empty }, { "body_stall", body_stall }, { "body_slow_but_alive", body_slow_but_alive },
    { "body_deadline", body_deadline }, { "body_broken", body_broken }, { "body_no_leak", body_no_leak },
#ifndef OLD_TREE
    { "reader_limits", reader_limits },
#endif
};

int main(int argc, char **argv)
{
    int ran = 0;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
    {
        if (argc > 1 && strcmp(argv[1], cases[i].name) != 0)
            continue;
        int before = failures;
        cases[i].fn();
        ran++;
        printf("%-22s %s\n", cases[i].name, failures == before ? "ok" : "FAILED");
    }
    if (ran == 0)
    {
        printf("no such case\n");
        return 2;
    }
    printf("test_handlers: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
