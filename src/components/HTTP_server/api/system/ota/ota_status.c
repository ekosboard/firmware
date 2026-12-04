#include <stdio.h>
#include "esp_log.h"
#include "esp_http_server.h"
#include "ota_context.h"
#include "cJSON.h"

static const char *TAG = "/api/system/ota/status";

esp_err_t ota_status_get_handler(httpd_req_t *req)
{
    ESP_LOGV(TAG, "GET");

    /* One consistent reading (it also gives up a session that has had no byte for 60 s). */
    ota_progress_t p;
    ota_context_get_progress(&p);

    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "state", p.phase == OTA_PHASE_WRITING ? "writing" : "idle");
    cJSON_AddNumberToObject(root, "offset", p.offset);
    cJSON_AddNumberToObject(root, "total", p.total);

    int progress = 0;
    if (p.total > 0)
        progress = (int)((p.offset * 100) / p.total);

    cJSON_AddNumberToObject(root, "progress", progress);

    /* Optional field (API 0.7.0): present from a failure until the next start accepted, absent otherwise */
    const char *error = ota_failure_code(p.failure);
    if (error != NULL)
        cJSON_AddStringToObject(root, "error", error);

    char *s = cJSON_PrintUnformatted(root);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, s);

    free(s);
    cJSON_Delete(root);

    return ESP_OK;
}
