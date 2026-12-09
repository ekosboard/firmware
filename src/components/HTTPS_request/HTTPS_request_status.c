#include "HTTPS_request.h"
#include "crt_bundle_ekos.h"
#include "esp_log.h"

static const char *TAG = "HTTPS_request_status";

esp_err_t https_get_status(const char *url, int timeout_ms, int *out_status)
{
    if (out_status)
        *out_status = -1;

    /* Never logs the URL: it can carry a token. The client itself prints a URL that it cannot parse, hence
     * the check here, before it sees it. */
    if (!https_url_is_valid(url))
    {
        ESP_LOGW(TAG, "URL refused (empty, too long, wrong scheme, bad character or bad port)");
        return ESP_ERR_INVALID_ARG;
    }

    esp_http_client_config_t config = {
        .url = url,
        .crt_bundle_attach = ekos_crt_bundle_attach,     /* used for https only */
        .timeout_ms = timeout_ms,
        .disable_auto_redirect = true,
        .buffer_size = 512,
        .buffer_size_tx = 1024,                         /* the request line carries the whole URL */
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client)
    {
        ESP_LOGE(TAG, "Failed to init the HTTP client");
        return ESP_FAIL;
    }

    esp_http_client_set_method(client, HTTP_METHOD_GET);

    esp_err_t ret = esp_http_client_open(client, 0);
    if (ret == ESP_OK)
    {
        if (esp_http_client_fetch_headers(client) < 0)
            ret = ESP_ERR_HTTP_FETCH_HEADER;
        else if (out_status)
            *out_status = esp_http_client_get_status_code(client);
    }

    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return ret;
}
