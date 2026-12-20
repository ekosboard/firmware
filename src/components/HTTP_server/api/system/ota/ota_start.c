#include <stdio.h>
#include "HTTP_server.h"
#include "esp_log.h"
#include "esp_http_server.h"
#include "battery_monitor.h"
#include "ota_context.h"
#include "cJSON.h"

static const char *TAG = "/api/system/ota/start";

esp_err_t ota_start_post_handler(httpd_req_t *req)
{
    ESP_LOGV(TAG, "POST");

    char *content = NULL;
    if (read_http_request_content(req, &content, HTTP_BODY_MAX_SMALL) != ESP_OK)
    {
        return ESP_FAIL;
    }

    size_t total_size = 0;
    char session_id[33] = {0};

    if (content != NULL)
    {
        /* A body nested too deep is refused. A body that is not JSON is still read as "no parameters" (an update of unknown
         * size), as it always was. */
        if (!json_depth_within(content, JSON_DEPTH_MAX))
        {
            free(content);
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
            return ESP_FAIL;
        }
        cJSON *json = json_parse_limited(content);
        if (json != NULL)
        {
            cJSON *jsize = cJSON_GetObjectItem(json, "size");
            if (jsize && cJSON_IsNumber(jsize))
            {
                total_size = (size_t)jsize->valuedouble;
            }

            cJSON *jsession = cJSON_GetObjectItem(json, "session_id");
            if (jsession != NULL && cJSON_IsString(jsession))
            {
                strncpy(session_id, jsession->valuestring, sizeof(session_id)-1);
            }

            cJSON_Delete(json);
        }
        free(content);
    }

    /* Refused on a low battery with no USB (tier low or empty, battery_monitor.h): an update takes 30 to 80 s of
     * Wi-Fi and flash writes on a cell that has about 10 percent left. Same answer shape as every error of the
     * OTA routes (HTTP 200, status "error"); the message is not an esp_err name. fw#31. */
    bool battery_ok = battery_ok_for_ota();
    esp_err_t err = battery_ok ? ota_context_start(total_size, session_id[0] ? session_id : NULL) : ESP_FAIL;
    cJSON *root = cJSON_CreateObject();
    if (err == ESP_OK)
    {
        cJSON_AddStringToObject(root, "status", "ready");
        cJSON_AddStringToObject(root, "session", session_id[0] ? session_id : "auto");
        cJSON_AddNumberToObject(root, "offset", 0);
    }
    else
    {
        cJSON_AddStringToObject(root, "status", "error");
        cJSON_AddStringToObject(root, "error", battery_ok ? esp_err_to_name(err) : "BATTERY_LOW");
    }

    char *s = cJSON_PrintUnformatted(root);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, s);

    free(s);
    cJSON_Delete(root);

    return ESP_OK;
}
