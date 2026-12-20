#include "API_system.h"
#include "cfg_time_body.h"
#include "clock_source.h"
#include "cJSON.h"
#include <string.h>

static const char *TAG = "/api/system/config/time";

/* {"epoch":1797768201.532} is about 24 bytes, and the body may carry keys of a later version; more is not a request of ours. */
#define TIME_BODY_MAX    256

static esp_err_t send_info(httpd_req_t *req, const clock_info_t *info, const bool *applied)
{
    char *json = cfg_time_body_print(info, applied);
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

/* GET /api/system/config/time: the clock of the board and where it comes from. */
esp_err_t time_get_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "GET");
    clock_info_t info;
    clock_source_get(&info);
    return send_info(req, &info, NULL);
}

/* POST /api/system/config/time {"epoch": seconds since 1970, UTC}: the app gives the board the time. SNTP wins: the request
 * is answered 200 with applied false when SNTP set the clock less than 24 hours ago (clock_source_core.h). Applied: the
 * clock is set, and the widgets that show the time of day are redrawn (the callback main registered). */
esp_err_t time_post_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "POST");

    if (req->content_len == 0)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Empty body");
        return ESP_FAIL;
    }
    if (req->content_len > TIME_BODY_MAX)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Body too large");
        return ESP_FAIL;
    }

    char buf[TIME_BODY_MAX + 1];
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

    double epoch;
    const char *why = NULL;
    if (!cfg_time_body_parse(buf, received, &epoch, &why))
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, why);
        return ESP_FAIL;
    }

    clock_set_decision_t decision;
    clock_info_t after;
    esp_err_t err = clock_source_set_from_app(epoch, &decision, &after);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "the clock was not set: %s", esp_err_to_name(err));
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Clock error");
        return err;
    }
    if (decision == CLOCK_SET_OUT_OF_RANGE)     /* cfg_time_body_parse() checked it: only if the two ever disagree */
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "epoch out of range");
        return ESP_FAIL;
    }

    const bool applied = (decision == CLOCK_SET_APPLY);
    return send_info(req, &after, &applied);
}
