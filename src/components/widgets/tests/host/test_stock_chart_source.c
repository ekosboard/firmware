/* Host test of stock_chart_source.c, the data side of the widget (the AlphaVantage source): the parser of the answer, the request, the
 * mapping of the HTTP status, and the whole fetch with a script standing in for https_get_dyn(). The point of the file is defect 1 of
 * the old widget: whatever comes back (a refused key, the "Note" of a reached quota, an unexpected document, fewer prices than
 * asked), the series the caller holds is either the old one or a complete new one, never a half-written array. Also the log (never
 * the URL, the key or a price) and what a long answer costs in RAM.
 * Real cJSON, gcc, ASan, UBSan and LeakSanitizer. Exit status 0 = every check passed. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "esp_err.h"
#include "esp_log.h"
#include "HTTPS_request.h"
#include "stock_chart_source.h"

static int g_checks, g_failed;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_INT(a, b) do { long x_ = (long)(a), y_ = (long)(b); g_checks++; if (x_ != y_) { g_failed++; \
    printf("FAIL %s:%d: %s is %ld, wanted %ld\n", __FILE__, __LINE__, #a, x_, y_); } } while (0)
#define CHECK_STR(a, b) do { const char *x_ = (a), *y_ = (b); g_checks++; if (strcmp(x_, y_) != 0) { g_failed++; \
    printf("FAIL %s:%d: %s is \"%s\", wanted \"%s\"\n", __FILE__, __LINE__, #a, x_, y_); } } while (0)

/* ------------------------------------------------------------------ the platform */

static char g_log[1 << 14];
static size_t g_log_used;
void harness_log(const char *level, const char *tag, const char *fmt, ...)
{
    va_list ap;
    if (g_log_used + 300 >= sizeof(g_log))
        return;
    g_log_used += (size_t)snprintf(g_log + g_log_used, 60, "%s (%s) ", level, tag);
    va_start(ap, fmt);
    g_log_used += (size_t)vsnprintf(g_log + g_log_used, 230, fmt, ap);
    va_end(ap);
    g_log[g_log_used++] = '\n';
    g_log[g_log_used] = '\0';
}
static void log_reset(void) { g_log_used = 0; g_log[0] = '\0'; }

/* The script of https_get_dyn(): what the next request returns. */
static struct {
    esp_err_t   err;
    int         status;
    const char  *body;          /* NULL: no buffer */
    int         calls;
    char        last_url[400];
} g_http;

esp_err_t https_get_dyn(const char *url, char **out_buf, int *out_status, int *out_len)
{
    g_http.calls++;
    snprintf(g_http.last_url, sizeof(g_http.last_url), "%s", url);
    *out_buf = g_http.body ? strdup(g_http.body) : NULL;        /* also on an error: the caller frees what it finds, like with the real one */
    *out_status = g_http.status;
    *out_len = g_http.body ? (int)strlen(g_http.body) : 0;
    return g_http.err;
}

/* ------------------------------------------------------------------ documents */

/* The answer of GOLD_SILVER_HISTORY: `n` entries, the most recent first. The price of the entry k (0 = the newest) is 4000 + n - k, with
 * cents, so that the order is easy to read back: the oldest of n is 4000.25, the newest 4000 + n + .25. */
static char *document(int n, const char *prefix)
{
    size_t cap = 200 + (size_t)n * 60;
    char *s = malloc(cap), *p = s;

    p += sprintf(p, "{%s\"nominal\":\"currency\",\"interval\":\"daily\",\"data\":[", prefix ? prefix : "");
    for (int k = 0; k < n; k++)
        p += sprintf(p, "%s{\"date\":\"2026-%02d-%02d\",\"price\":\"%d.25\"}", k ? "," : "", 12 - (k / 28) % 12, 28 - k % 28, 4000 + n - k);
    sprintf(p, "]}");
    return s;
}

#define POISON 0xA5
static void poison(stock_series_t *s) { memset(s, POISON, sizeof(*s)); }
static bool untouched(const stock_series_t *s)
{
    const unsigned char *p = (const unsigned char *)s;

    for (size_t i = 0; i < sizeof(*s); i++)
        if (p[i] != POISON)
            return false;
    return true;
}

/* A parse that must fail with `want`, and leave the series as it was. */
static void must_fail(const char *what, const char *body, stock_src_status_t want)
{
    stock_series_t s;

    poison(&s);
    const stock_src_status_t got = stock_source_parse(body, &s);

    if (got != want)
        printf("  (%s: status %s, wanted %s)\n", what, stock_source_status_name(got), stock_source_status_name(want));
    CHECK(got == want);
    if (!untouched(&s))
        printf("  (%s: the series was written although the answer failed)\n", what);
    CHECK(untouched(&s));
}

/* ------------------------------------------------------------------ the parser */

static void test_parse_ok(void)
{
    stock_series_t s;
    char *doc;

    /* 300 entries (a long history): the 50 most recent, oldest first */
    doc = document(300, NULL);
    poison(&s);
    CHECK(stock_source_parse(doc, &s) == STOCK_SRC_OK);
    CHECK_INT(s.count, 50);
    CHECK(s.points[0] == 4000 + 300 - 49 + .25);        /* the 50th most recent */
    CHECK(s.points[49] == 4000 + 300 + .25);            /* the newest */
    for (int i = 1; i < 50; i++)
        CHECK(s.points[i] == s.points[i - 1] + 1.0);
    CHECK_STR(s.symbol, "");                            /* the source does not say */
    CHECK_STR(s.currency, "");
    free(doc);

    /* exactly 50, 51, 3 and 2 entries */
    const int sizes[] = { 50, 51, 3, 2 };
    const int wanted[] = { 50, 50, 3, 2 };
    for (int k = 0; k < 4; k++)
    {
        doc = document(sizes[k], NULL);
        poison(&s);
        CHECK(stock_source_parse(doc, &s) == STOCK_SRC_OK);
        CHECK_INT(s.count, wanted[k]);
        CHECK(s.points[s.count - 1] == 4000 + sizes[k] + .25);
        CHECK(s.points[0] == 4000 + sizes[k] - (wanted[k] - 1) + .25);
        free(doc);
    }

    /* the other keys of the document are of no interest, and may come before or after "data"; the key is case sensitive */
    doc = document(5, "\"name\":\"Gold\",\"unit\":\"USD per ounce\",\"Data\":42,");
    poison(&s);
    CHECK(stock_source_parse(doc, &s) == STOCK_SRC_OK);
    CHECK_INT(s.count, 5);
    free(doc);

    /* prices as numbers, as strings with spaces, negative, with an exponent, in the one list */
    poison(&s);
    CHECK(stock_source_parse("{\"data\":[{\"price\":\"3.5\"},{\"price\":2.25},{\"price\":\" 1.5 \"},{\"price\":\"-0.75\"},{\"price\":\"1e2\"}]}", &s) == STOCK_SRC_OK);
    CHECK_INT(s.count, 5);
    CHECK(s.points[4] == 3.5 && s.points[3] == 2.25 && s.points[2] == 1.5 && s.points[1] == -0.75 && s.points[0] == 100.0);

    /* an entry with no value that day (AlphaVantage writes "."), no price, a price that is no price, a non-object: skipped, never
     * replaced by anything; what is left is the series, in order */
    poison(&s);
    CHECK(stock_source_parse("{\"data\":[{\"price\":\"10\"},{\"price\":\".\"},{\"date\":\"x\"},{\"price\":\"\"},{\"price\":\"abc\"},"
                "{\"price\":\"7x\"},7,null,\"s\",[1],{\"price\":null},{\"price\":true},{\"price\":\"nan\"},{\"price\":\"inf\"},"
                "{\"price\":\"-inf\"},{\"price\":\"1e999\"},{\"price\":\"2e9\"},{\"price\":\"9\"},{\"price\":\"8\"}]}", &s) == STOCK_SRC_OK);
    CHECK_INT(s.count, 3);
    CHECK(s.points[0] == 8.0 && s.points[1] == 9.0 && s.points[2] == 10.0);

    /* the 50 usable prices are counted, not the 50 first entries: holes do not eat the window */
    {
        char *big = malloc(4000), *p = big;
        p += sprintf(p, "{\"data\":[");
        for (int k = 0; k < 70; k++)
            p += sprintf(p, "%s{\"price\":\"%s\"}", k ? "," : "", (k % 5 == 4) ? "." : "100.5");
        sprintf(p, "]}");
        poison(&s);
        CHECK(stock_source_parse(big, &s) == STOCK_SRC_OK);
        CHECK_INT(s.count, 50);
        free(big);
    }
}

static void test_parse_failures(void)
{
    /* defect 1: every one of these used to leave the draw function an array that nothing had written */
    must_fail("quota Note", "{\"Note\":\"Thank you for using Alpha Vantage! Our standard API call frequency is 5 calls per minute.\"}", STOCK_SRC_LIMIT);
    must_fail("quota Information", "{\"Information\":\"Thank you for using Alpha Vantage! Our standard API rate limit is 25 requests per day.\"}", STOCK_SRC_LIMIT);
    must_fail("Note with an empty data", "{\"Note\":\"x\",\"data\":[]}", STOCK_SRC_TOO_SHORT);
    must_fail("refused key", "{\"Error Message\":\"the parameter apikey is invalid or missing.\"}", STOCK_SRC_REFUSED);
    must_fail("refused symbol", "{\"Error Message\":\"Invalid API call. Please retry or visit the documentation.\"}", STOCK_SRC_REFUSED);
    must_fail("unexpected document", "{\"foo\":\"bar\"}", STOCK_SRC_FORMAT);
    must_fail("empty object", "{}", STOCK_SRC_FORMAT);
    must_fail("data is an object", "{\"data\":{\"price\":\"1\"}}", STOCK_SRC_FORMAT);
    must_fail("data is a string", "{\"data\":\"x\"}", STOCK_SRC_FORMAT);
    must_fail("data is null", "{\"data\":null}", STOCK_SRC_FORMAT);
    must_fail("root is an array", "[{\"price\":\"1\"},{\"price\":\"2\"}]", STOCK_SRC_FORMAT);
    must_fail("root is a number", "42", STOCK_SRC_FORMAT);
    must_fail("root is null", "null", STOCK_SRC_FORMAT);
    must_fail("html page", "<html><body>Bad gateway</body></html>", STOCK_SRC_FORMAT);
    must_fail("empty body", "", STOCK_SRC_FORMAT);
    must_fail("blank body", "   \n", STOCK_SRC_FORMAT);
    must_fail("cut document", "{\"data\":[{\"price\":\"1\"},{\"pri", STOCK_SRC_FORMAT);
    must_fail("NULL body", NULL, STOCK_SRC_FORMAT);

    /* fewer than 2 usable prices: a series of one point has no variation */
    must_fail("empty data", "{\"data\":[]}", STOCK_SRC_TOO_SHORT);
    must_fail("one entry", "{\"data\":[{\"price\":\"1\"}]}", STOCK_SRC_TOO_SHORT);
    must_fail("one usable of three", "{\"data\":[{\"price\":\".\"},{\"price\":\"5\"},{\"price\":\".\"}]}", STOCK_SRC_TOO_SHORT);
    must_fail("none usable", "{\"data\":[{\"price\":\".\"},{\"price\":\".\"},{\"price\":\".\"}]}", STOCK_SRC_TOO_SHORT);
    must_fail("entries without a price", "{\"data\":[{\"date\":\"a\"},{\"date\":\"b\"}]}", STOCK_SRC_TOO_SHORT);

    stock_series_t s;
    CHECK(stock_source_parse("{}", NULL) == STOCK_SRC_FORMAT);          /* no destination: no crash */
    poison(&s);
    CHECK(stock_source_parse(NULL, &s) == STOCK_SRC_FORMAT);
}

/* Every prefix of a good answer, and bytes of it changed at random: never a crash, never a series that is not complete. */
static void test_parse_fuzz(void)
{
    char *doc = document(60, "\"nominal\":\"currency\",");
    const size_t n = strlen(doc);
    stock_series_t s;

    for (size_t cut = 0; cut <= n; cut++)
    {
        char *c = strndup(doc, cut);

        poison(&s);
        const stock_src_status_t st = stock_source_parse(c, &s);
        if (st == STOCK_SRC_OK)
        {
            CHECK(s.count >= 2 && s.count <= 50);       /* a cut that still parses is not possible here: the closing brackets are missing */
            CHECK(cut == n);
        }
        else
        {
            CHECK(untouched(&s));
        }
        free(c);
    }

    srand(20261220);
    for (int round = 0; round < 20000; round++)
    {
        char *c = strdup(doc);

        for (int k = 0, m = 1 + rand() % 6; k < m; k++)
            c[rand() % n] = (char)(rand() % 256);
        c[n - (size_t)(rand() % 3)] = '\0';             /* and sometimes cut */
        poison(&s);
        const stock_src_status_t st = stock_source_parse(c, &s);
        if (st == STOCK_SRC_OK)
        {
            CHECK(s.count >= 2 && s.count <= 50);
            for (uint32_t i = 0; i < s.count; i++)
                CHECK(s.points[i] == s.points[i] && s.points[i] > -1e10 && s.points[i] < 1e10);     /* finite, sane */
        }
        else
        {
            CHECK(untouched(&s));
        }
        free(c);
    }
    free(doc);
}

/* ------------------------------------------------------------------ the request */

static void test_url(void)
{
    char url[256];
    const stock_source_request_t ok = { "XAU", "daily", "KEY123", "GOLD_SILVER_HISTORY" };

    /* the same text as before the rework: the request does not change */
    CHECK(stock_source_url(&ok, url, sizeof(url)) == STOCK_SRC_OK);
    CHECK_STR(url, "https://www.alphavantage.co/query?function=GOLD_SILVER_HISTORY&symbol=XAU&interval=daily&apikey=KEY123");

    /* the two settings that have a default */
    const stock_source_request_t dflt = { "XAG", NULL, "K", "" };
    CHECK(stock_source_url(&dflt, url, sizeof(url)) == STOCK_SRC_OK);
    CHECK_STR(url, "https://www.alphavantage.co/query?function=GOLD_SILVER_HISTORY&symbol=XAG&interval=daily&apikey=K");
    const stock_source_request_t weekly = { "XAU", "weekly", "K", "GOLD_SILVER_HISTORY" };
    CHECK(stock_source_url(&weekly, url, sizeof(url)) == STOCK_SRC_OK);
    CHECK(strstr(url, "interval=weekly") != NULL);

    /* nothing to ask without a symbol or a key: no request at all */
    const stock_source_request_t no_key = { "XAU", "daily", "", "GOLD_SILVER_HISTORY" };
    const stock_source_request_t null_key = { "XAU", "daily", NULL, "GOLD_SILVER_HISTORY" };
    const stock_source_request_t no_symbol = { "", "daily", "K", "GOLD_SILVER_HISTORY" };
    const stock_source_request_t null_symbol = { NULL, "daily", "K", "GOLD_SILVER_HISTORY" };
    CHECK(stock_source_url(&no_key, url, sizeof(url)) == STOCK_SRC_NOT_CONFIGURED);
    CHECK(stock_source_url(&null_key, url, sizeof(url)) == STOCK_SRC_NOT_CONFIGURED);
    CHECK(stock_source_url(&no_symbol, url, sizeof(url)) == STOCK_SRC_NOT_CONFIGURED);
    CHECK(stock_source_url(&null_symbol, url, sizeof(url)) == STOCK_SRC_NOT_CONFIGURED);
    CHECK(stock_source_url(NULL, url, sizeof(url)) == STOCK_SRC_NOT_CONFIGURED);
    CHECK(stock_source_url(&ok, NULL, 10) == STOCK_SRC_NOT_CONFIGURED);
    CHECK(stock_source_url(&ok, url, 0) == STOCK_SRC_NOT_CONFIGURED);
    CHECK_STR(url, "");     /* untouched by the failures above except the first four, which leave an empty text */

    /* a request that does not fit is not sent cut (half a key would only come back refused), and leaves nothing of the key in the buffer */
    char tiny[40];
    memset(tiny, 'x', sizeof(tiny));
    CHECK(stock_source_url(&ok, tiny, sizeof(tiny)) == STOCK_SRC_NOT_CONFIGURED);
    for (size_t i = 0; i < sizeof(tiny); i++)
        CHECK(tiny[i] == '\0');
    char exact[130];
    const int len = snprintf(NULL, 0, "https://www.alphavantage.co/query?function=GOLD_SILVER_HISTORY&symbol=XAU&interval=daily&apikey=KEY123");
    CHECK(stock_source_url(&ok, exact, (size_t)len + 1) == STOCK_SRC_OK);       /* the exact size is enough */
    CHECK(stock_source_url(&ok, exact, (size_t)len) == STOCK_SRC_NOT_CONFIGURED);   /* one byte less is not */
}

static void test_http_status(void)
{
    CHECK(stock_source_status_from_http(200) == STOCK_SRC_OK);
    CHECK(stock_source_status_from_http(429) == STOCK_SRC_LIMIT);
    CHECK(stock_source_status_from_http(401) == STOCK_SRC_REFUSED);
    CHECK(stock_source_status_from_http(403) == STOCK_SRC_REFUSED);
    CHECK(stock_source_status_from_http(404) == STOCK_SRC_REFUSED);
    CHECK(stock_source_status_from_http(410) == STOCK_SRC_REFUSED);
    CHECK(stock_source_status_from_http(500) == STOCK_SRC_NO_NETWORK);
    CHECK(stock_source_status_from_http(502) == STOCK_SRC_NO_NETWORK);
    CHECK(stock_source_status_from_http(503) == STOCK_SRC_NO_NETWORK);
    CHECK(stock_source_status_from_http(301) == STOCK_SRC_NO_NETWORK);
    CHECK(stock_source_status_from_http(-1) == STOCK_SRC_NO_NETWORK);
    CHECK(stock_source_status_from_http(0) == STOCK_SRC_NO_NETWORK);
    for (int st = STOCK_SRC_OK; st <= STOCK_SRC_NO_MEMORY; st++)
        CHECK(strlen(stock_source_status_name((stock_src_status_t)st)) > 0 && strcmp(stock_source_status_name((stock_src_status_t)st), "unknown") != 0);
}

/* ------------------------------------------------------------------ the whole fetch, with a script for the network */

static void script(esp_err_t err, int status, const char *body)
{
    g_http.err = err;
    g_http.status = status;
    g_http.body = body;
}

static void test_fetch(void)
{
    const stock_source_request_t req = { "XAU", "daily", "SECRETKEY99", "GOLD_SILVER_HISTORY" };
    stock_series_t s;
    char *good = document(60, NULL);
    const char *big_note = "{\"Information\":\"Thank you for using Alpha Vantage! Our standard API rate limit is 25 requests per day.\"}";

    /* success */
    log_reset();
    g_http.calls = 0;
    script(ESP_OK, 200, good);
    poison(&s);
    CHECK(stock_source_fetch(&req, &s) == STOCK_SRC_OK);
    CHECK_INT(s.count, 50);
    CHECK_INT(g_http.calls, 1);
    CHECK_STR(g_http.last_url, "https://www.alphavantage.co/query?function=GOLD_SILVER_HISTORY&symbol=XAU&interval=daily&apikey=SECRETKEY99");

    /* each failure, with the series untouched and the right word for it */
    const struct { const char *what; esp_err_t err; int status; const char *body; stock_src_status_t want; } cases[] = {
        { "no network",         ESP_FAIL,       -1,  NULL,          STOCK_SRC_NO_NETWORK },
        { "no network, buffer", ESP_FAIL,       -1,  good,          STOCK_SRC_NO_NETWORK },   /* a read that failed after the allocation */
        { "no memory",          ESP_ERR_NO_MEM, -1,  NULL,          STOCK_SRC_NO_MEMORY },
        { "ok, no buffer",      ESP_OK,         200, NULL,          STOCK_SRC_NO_NETWORK },
        { "quota (200 + Info)", ESP_OK,         200, big_note,      STOCK_SRC_LIMIT },
        { "429",                ESP_OK,         429, big_note,      STOCK_SRC_LIMIT },
        { "401",                ESP_OK,         401, "{\"Error Message\":\"x\"}", STOCK_SRC_REFUSED },
        { "403 with a good body", ESP_OK,       403, good,          STOCK_SRC_REFUSED },     /* the status decides, not the body */
        { "404",                ESP_OK,         404, "not found",   STOCK_SRC_REFUSED },
        { "403, no body",       ESP_OK,         403, NULL,          STOCK_SRC_REFUSED },     /* the real https_get_dyn leaves no buffer for an empty body */
        { "401, no body",       ESP_OK,         401, NULL,          STOCK_SRC_REFUSED },
        { "429, no body",       ESP_OK,         429, NULL,          STOCK_SRC_LIMIT },
        { "500",                ESP_OK,         500, "oops",        STOCK_SRC_NO_NETWORK },
        { "503, no body",       ESP_OK,         503, NULL,          STOCK_SRC_NO_NETWORK },
        { "html on 200",        ESP_OK,         200, "<html></html>", STOCK_SRC_FORMAT },
        { "refused symbol",     ESP_OK,         200, "{\"Error Message\":\"Invalid API call\"}", STOCK_SRC_REFUSED },
        { "one price",          ESP_OK,         200, "{\"data\":[{\"price\":\"5\"}]}", STOCK_SRC_TOO_SHORT },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
    {
        script(cases[i].err, cases[i].status, cases[i].body);
        poison(&s);
        const stock_src_status_t got = stock_source_fetch(&req, &s);
        if (got != cases[i].want)
            printf("  (%s: %s, wanted %s)\n", cases[i].what, stock_source_status_name(got), stock_source_status_name(cases[i].want));
        CHECK(got == cases[i].want);
        CHECK(untouched(&s));
    }

    /* no key, no symbol: nothing is asked (a request with an empty key can only come back refused) */
    g_http.calls = 0;
    const stock_source_request_t no_key = { "XAU", "daily", "", "GOLD_SILVER_HISTORY" };
    script(ESP_OK, 200, good);
    poison(&s);
    CHECK(stock_source_fetch(&no_key, &s) == STOCK_SRC_NOT_CONFIGURED);
    CHECK(untouched(&s));
    CHECK_INT(g_http.calls, 0);
    CHECK(stock_source_fetch(NULL, &s) == STOCK_SRC_NOT_CONFIGURED);
    CHECK_INT(g_http.calls, 0);

    /* a series that is held stays when the next update fails, and is replaced whole when it works */
    stock_series_t held;
    script(ESP_OK, 200, good);
    CHECK(stock_source_fetch(&req, &held) == STOCK_SRC_OK);
    const stock_series_t before = held;
    script(ESP_OK, 200, big_note);
    CHECK(stock_source_fetch(&req, &held) == STOCK_SRC_LIMIT);
    CHECK(memcmp(&before, &held, sizeof(held)) == 0);
    char *newer = document(80, NULL);
    script(ESP_OK, 200, newer);
    CHECK(stock_source_fetch(&req, &held) == STOCK_SRC_OK);
    CHECK(held.points[49] == 4000 + 80 + .25);

    /* the log: what happened, never the address, the key, the symbol or a price */
    script(ESP_OK, 200, good);
    stock_source_fetch(&req, &s);
    script(ESP_OK, 200, big_note);
    stock_source_fetch(&req, &s);
    stock_source_fetch(&no_key, &s);
    script(ESP_FAIL, -1, NULL);
    stock_source_fetch(&req, &s);
    CHECK(strlen(g_log) > 0);
    CHECK(strstr(g_log, "SECRETKEY99") == NULL);
    CHECK(strstr(g_log, "alphavantage") == NULL);
    CHECK(strstr(g_log, "apikey") == NULL);
    CHECK(strstr(g_log, "4080") == NULL && strstr(g_log, "4060") == NULL);
    CHECK(strstr(g_log, "XAU") == NULL);
    CHECK(strstr(g_log, "HTTP 200") != NULL);
    CHECK(strstr(g_log, "quota reached") != NULL);

    free(newer);
    free(good);
}

/* ------------------------------------------------------------------ what a long answer costs */

static struct { size_t blocks, bytes, peak_blocks, peak_bytes; } g_mem;

static void *counting_malloc(size_t n)
{
    size_t *p = malloc(n + sizeof(size_t) * 2);

    p[0] = n;
    g_mem.blocks++;
    g_mem.bytes += n;
    if (g_mem.bytes > g_mem.peak_bytes) g_mem.peak_bytes = g_mem.bytes;
    if (g_mem.blocks > g_mem.peak_blocks) g_mem.peak_blocks = g_mem.blocks;
    return p + 2;
}

static void counting_free(void *q)
{
    if (q == NULL)
        return;
    size_t *p = (size_t *)q - 2;

    g_mem.blocks--;
    g_mem.bytes -= p[0];
    free(p);
}

static void test_memory(void)
{
    static cJSON_Hooks hooks = { counting_malloc, counting_free };
    static cJSON_Hooks libc_hooks = { malloc, free };
    const int entries[] = { 1000, 5000, 10000 };
    stock_series_t s;

    cJSON_InitHooks(&hooks);
    for (int k = 0; k < 3; k++)
    {
        char *doc = document(entries[k], NULL);
        memset(&g_mem, 0, sizeof(g_mem));
        CHECK(stock_source_parse(doc, &s) == STOCK_SRC_OK);
        CHECK_INT(g_mem.blocks, 0);                                     /* everything is given back */
        const double per_entry_blocks = (double)g_mem.peak_blocks / entries[k];
        /* the 64-bit host: a node is 64 bytes. On the board (32 bits) a node is 40 bytes (3 pointers, an int, a pointer, an int, a double,
         * a pointer, double aligned on 8) and the heap adds about 4 bytes to each block: 3 nodes and 4 small strings per entry. */
        const double node_host = (double)sizeof(cJSON);
        const double bytes_host = (double)g_mem.peak_bytes / entries[k];
        const double bytes_board = bytes_host - 3 * (node_host - 40.0) + per_entry_blocks * 4.0;
        printf("  memory of cJSON_Parse on a %d entry answer (%zu bytes of text): %.1f blocks and %.0f bytes per entry on this host, about %.0f bytes per entry on the board (%.0f KB for the answer, %.1f times the text)\n",
                entries[k], strlen(doc), per_entry_blocks, bytes_host, bytes_board, bytes_board * entries[k] / 1024.0,
                bytes_board * entries[k] / (double)strlen(doc));
        CHECK_INT((long)(per_entry_blocks + 0.5), 7);
        free(doc);
    }
    cJSON_InitHooks(&libc_hooks);
}

int main(void)
{
    test_parse_ok();
    test_parse_failures();
    test_parse_fuzz();
    test_url();
    test_http_status();
    test_fetch();
    test_memory();
    printf("stock_chart_source: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
