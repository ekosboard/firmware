#include "API_system.h"
#include "cfg_time_format_body.h"
#include "time_format_store.h"
#include "cJSON.h"
#include <string.h>

static const char *TAG = "/api/system/config/time-format";

/* {"time_format":"12h"} is about 22 bytes, and the body may carry keys of a later version; more is not a request of ours. */
#define TIME_FORMAT_BODY_MAX    256

/* The answer of GET and POST: what is stored now (or the default). */
static esp_err_t send_current(httpd_req_t *req)
{
    cJSON *root = cJSON_CreateObject();
    if (root == NULL)
    {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, NULL);
        return ESP_FAIL;
    }
    cJSON_AddStringToObject(root, "time_format", time_format_str(time_format_store_get()));

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (json == NULL)
    {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, NULL);
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, json);
    free(json);
    return ESP_OK;
}

esp_err_t time_format_get_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "GET");
    return send_current(req);
}

/* POST /api/system/config/time-format {"time_format": "24h" | "12h"}: stored, in force at once, the widgets that show
 * the time of day are redrawn (time_format_store_set calls the callback main registered). */
esp_err_t time_format_post_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "POST");

    if (req->content_len == 0)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Empty body");
        return ESP_FAIL;
    }
    if (req->content_len > TIME_FORMAT_BODY_MAX)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Body too large");
        return ESP_FAIL;
    }

    char buf[TIME_FORMAT_BODY_MAX + 1];
    size_t received = 0;
    while (received < req->content_len)
    {
        int ret = httpd_req_recv(req, buf + received, req->content_len - received);
        if (ret == HTTPD_SOCK_ERR_TIMEOUT)
            continue;
        if (ret <= 0)
        {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, NULL);
            return ESP_FAIL;
        }
        received += (size_t)ret;
    }
    buf[received] = '\0';

    time_format_t format;
    const char *why = NULL;
    if (!cfg_time_format_body_parse(buf, received, &format, &why))
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, why);
        return ESP_FAIL;
    }

    esp_err_t err = time_format_store_set(format);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "time format not stored: %s", esp_err_to_name(err));
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "NVS error");
        return err;
    }

    return send_current(req);
}
