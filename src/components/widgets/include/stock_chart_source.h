#ifndef STOCK_CHART_SOURCE_H
#define STOCK_CHART_SOURCE_H

/*
 * Where the prices of the stock_chart widget come from. THE boundary between the data and the drawing: the widget asks for a
 * series (stock_source_fetch) and gets either a small array of numbers or a reason why not; it never sees a URL, a key, a JSON
 * document or the name of a provider. Changing the source is changing this file and nothing else.
 *
 * Today the source is AlphaVantage, function GOLD_SILVER_HISTORY (gold and silver only):
 *   https://www.alphavantage.co/query?function=<function>&symbol=<symbol>&interval=<interval>&apikey=<apikey>
 *   answer: {"data":[{"date":"2026-12-19","price":"4235.60"}, ...]}  most recent first, the whole history
 * and an answer with a "Note" or "Information" (quota reached), or an "Error Message" (key or symbol refused), instead of "data".
 *
 * Contract of a source, whatever it reads:
 *   - `out` is written ONLY when the status is STOCK_SRC_OK, and then completely: 2 to STOCK_SERIES_MAX finite prices, the
 *     oldest first, `count` set, `symbol` and `currency` possibly empty. On any other status `out` is left as it was: a failed
 *     update can never show a half-filled array (the defect of the old widget, which drew an uninitialised one).
 *   - It never logs the URL, the key or a price (the URL carries the key).
 *   - It is called under the LVGL lock, like every update function; it blocks for the duration of the request.
 *
 * Pure (cJSON only, no ESP-IDF call) except stock_source_fetch(), which sends the request (HTTPS_request.h): the host tests
 * stand a replacement of https_get_dyn() in for it (components/widgets/tests/host/run-stock-chart.sh).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define STOCK_SERIES_MAX        50
#define STOCK_SERIES_SYMBOL_MAX 16      /* NUL included */
#define STOCK_SERIES_CURRENCY_MAX 8     /* NUL included */

typedef struct {
    double      points[STOCK_SERIES_MAX];       /* oldest first */
    uint32_t    count;                          /* 2 .. STOCK_SERIES_MAX after an OK, else not meaningful */
    char        symbol[STOCK_SERIES_SYMBOL_MAX];        /* the symbol the source answered for, "" when it does not say */
    char        currency[STOCK_SERIES_CURRENCY_MAX];    /* "USD", "" when the source does not say (AlphaVantage: never) */
} stock_series_t;

typedef enum {
    STOCK_SRC_OK = 0,
    STOCK_SRC_NOT_CONFIGURED,   /* no symbol or no key: nothing was asked */
    STOCK_SRC_NO_NETWORK,       /* no answer: no Wi-Fi, DNS, TLS, timeout, or a server error (5xx) */
    STOCK_SRC_REFUSED,          /* the server says no: 401, 403, 404, 410, or an "Error Message": the key or the symbol is wrong */
    STOCK_SRC_LIMIT,            /* the quota is reached: 429, or a "Note" / "Information" */
    STOCK_SRC_FORMAT,           /* an answer that is not the expected document */
    STOCK_SRC_TOO_SHORT,        /* the document is right, with fewer than 2 usable prices */
    STOCK_SRC_NO_MEMORY
} stock_src_status_t;

const char *stock_source_status_name(stock_src_status_t status);   /* "ok", "not configured", ... for the log */

/* The settings the request is made from (strings of the settings of the widget; NULL is an absent setting). Today: AlphaVantage's
 * four. A later source reads what it needs and ignores the rest. */
typedef struct {
    const char *symbol;
    const char *interval;       /* "daily" when NULL or empty */
    const char *apikey;
    const char *function;       /* "GOLD_SILVER_HISTORY" when NULL or empty */
} stock_source_request_t;

/* Builds the URL of the request into buf. STOCK_SRC_NOT_CONFIGURED when the symbol or the key is missing or empty, or when the URL does not fit. */
stock_src_status_t stock_source_url(const stock_source_request_t *req, char *buf, size_t size);

/* The status of an HTTP answer that is not a 200: what the widget says about it. */
stock_src_status_t stock_source_status_from_http(int http_status);

/* Reads the body of an answer into a series. Pure: no network. `body` is a NUL-terminated text and is not modified. */
stock_src_status_t stock_source_parse(const char *body, stock_series_t *out);

/* Request + parse. The one function of this file that touches the network. */
stock_src_status_t stock_source_fetch(const stock_source_request_t *req, stock_series_t *out);

#ifdef __cplusplus
}
#endif

#endif /* STOCK_CHART_SOURCE_H */
