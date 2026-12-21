#include "stock_chart_source.h"
#include "HTTPS_request.h"
#include "cJSON.h"
#include "esp_err.h"
#include "esp_log.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* See stock_chart_source.h. This file is the AlphaVantage source; the lot that moves to an EKOS proxy rewrites stock_source_url(),
 * stock_source_status_from_http() and stock_source_parse(), and keeps the rest. */

static const char *TAG = "STOCK_SOURCE";

#define SRC_DEFAULT_INTERVAL    "daily"
#define SRC_DEFAULT_FUNCTION    "GOLD_SILVER_HISTORY"
#define SRC_PRICE_ABS_MAX       1e9         /* a price above this is not one: refused, so that "%.2f" stays short */

const char *stock_source_status_name(stock_src_status_t status)
{
    switch (status)
    {
    case STOCK_SRC_OK:              return "ok";
    case STOCK_SRC_NOT_CONFIGURED:  return "not configured";
    case STOCK_SRC_NO_NETWORK:      return "no network or server error";
    case STOCK_SRC_REFUSED:         return "refused (key or symbol)";
    case STOCK_SRC_LIMIT:           return "quota reached";
    case STOCK_SRC_FORMAT:          return "unexpected answer";
    case STOCK_SRC_TOO_SHORT:       return "fewer than 2 prices";
    case STOCK_SRC_NO_MEMORY:       return "no memory";
    }
    return "unknown";
}

static bool empty(const char *s)
{
    return s == NULL || s[0] == '\0';
}

stock_src_status_t stock_source_url(const stock_source_request_t *req, char *buf, size_t size)
{
    if (req == NULL || buf == NULL || size == 0)
        return STOCK_SRC_NOT_CONFIGURED;
    buf[0] = '\0';
    if (empty(req->symbol) || empty(req->apikey))
        return STOCK_SRC_NOT_CONFIGURED;

    const int n = snprintf(buf, size,
            "https://www.alphavantage.co/query?function=%s&symbol=%s&interval=%s&apikey=%s",
            empty(req->function) ? SRC_DEFAULT_FUNCTION : req->function,
            req->symbol,
            empty(req->interval) ? SRC_DEFAULT_INTERVAL : req->interval,
            req->apikey);

    if (n < 0 || (size_t)n >= size)     /* cut: a request with half a key would only come back refused */
    {
        memset(buf, 0, size);
        return STOCK_SRC_NOT_CONFIGURED;
    }
    return STOCK_SRC_OK;
}

stock_src_status_t stock_source_status_from_http(int http_status)
{
    if (http_status == 200)
        return STOCK_SRC_OK;
    if (http_status == 429)
        return STOCK_SRC_LIMIT;
    if (http_status == 401 || http_status == 403 || http_status == 404 || http_status == 410)
        return STOCK_SRC_REFUSED;
    return STOCK_SRC_NO_NETWORK;        /* 5xx, a redirect, an unknown code: nothing usable came, try again later */
}

/* A price of the document: a string such as "4235.60" or a number; finite and sane, else not a price. */
static bool entry_price(const cJSON *entry, double *out)
{
    if (!cJSON_IsObject(entry))
        return false;

    const cJSON *price = cJSON_GetObjectItemCaseSensitive(entry, "price");
    double v;

    if (cJSON_IsNumber(price))
    {
        v = price->valuedouble;
    }
    else if (cJSON_IsString(price) && price->valuestring != NULL)
    {
        char *end = NULL;

        v = strtod(price->valuestring, &end);
        if (end == price->valuestring)
            return false;                   /* "." (AlphaVantage's way of saying "no value that day"), "" or text */
        while (*end == ' ')
            end++;
        if (*end != '\0')
            return false;
    }
    else
    {
        return false;
    }
    if (!isfinite(v) || fabs(v) > SRC_PRICE_ABS_MAX)
        return false;
    *out = v;
    return true;
}

stock_src_status_t stock_source_parse(const char *body, stock_series_t *out)
{
    if (body == NULL || out == NULL)
        return STOCK_SRC_FORMAT;

    cJSON *root = cJSON_Parse(body);
    if (root == NULL)
        return STOCK_SRC_FORMAT;            /* cJSON gives no way to tell a broken text from a lack of memory: the cause is logged by the caller */

    stock_src_status_t status = STOCK_SRC_FORMAT;

    do {
        if (!cJSON_IsObject(root))
            break;

        const cJSON *data = cJSON_GetObjectItemCaseSensitive(root, "data");

        if (!cJSON_IsArray(data))
        {
            if (cJSON_GetObjectItemCaseSensitive(root, "Note") != NULL || cJSON_GetObjectItemCaseSensitive(root, "Information") != NULL)
                status = STOCK_SRC_LIMIT;
            else if (cJSON_GetObjectItemCaseSensitive(root, "Error Message") != NULL)
                status = STOCK_SRC_REFUSED;
            break;
        }

        /* Most recent first: the first STOCK_SERIES_MAX usable prices count (an entry with no price, "." for instance, is a day
         * without a value: skipped, never replaced by anything) and are stored in the oldest-first order of a series. Two passes
         * over at most that many entries, so that nothing is written to `out` unless the whole series is there. */
        uint32_t n = 0;
        const cJSON *entry;
        double price;

        cJSON_ArrayForEach(entry, data)
        {
            if (n >= STOCK_SERIES_MAX)
                break;
            if (entry_price(entry, &price))
                n++;
        }
        if (n < 2)
        {
            status = STOCK_SRC_TOO_SHORT;
            break;
        }
        uint32_t k = 0;

        memset(out->points, 0, sizeof(out->points));
        cJSON_ArrayForEach(entry, data)
        {
            if (k >= n)
                break;
            if (entry_price(entry, &price))
                out->points[n - 1 - k++] = price;
        }
        out->count = n;
        out->symbol[0] = '\0';              /* AlphaVantage does not say which symbol it answered for, nor the currency */
        out->currency[0] = '\0';
        status = STOCK_SRC_OK;
    } while (0);

    cJSON_Delete(root);
    return status;
}

stock_src_status_t stock_source_fetch(const stock_source_request_t *req, stock_series_t *out)
{
    char url[256];
    stock_src_status_t status = stock_source_url(req, url, sizeof(url));

    if (status != STOCK_SRC_OK)
    {
        ESP_LOGW(TAG, "nothing asked: %s", stock_source_status_name(status));
        return status;
    }

    char *resp = NULL;
    int http = 0, len = 0;
    const esp_err_t err = https_get_dyn(url, &resp, &http, &len);

    memset(url, 0, sizeof(url));            /* it carries the key: not left on the stack */
    if (err == ESP_ERR_NO_MEM)
        status = STOCK_SRC_NO_MEMORY;
    else if (err != ESP_OK)
        status = STOCK_SRC_NO_NETWORK;
    else if (http != 200)
        status = stock_source_status_from_http(http);   /* an answer with a status and no body (a 403 often has none) still says why */
    else if (resp == NULL)
        status = STOCK_SRC_NO_NETWORK;
    else
        status = stock_source_parse(resp, out);

    ESP_LOGI(TAG, "HTTP %d, len=%d: %s", http, len, stock_source_status_name(status));
    if (resp != NULL)
        free(resp);
    return status;
}
