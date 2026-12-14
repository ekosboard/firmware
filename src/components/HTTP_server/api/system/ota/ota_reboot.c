#include <stdio.h>
#include "esp_log.h"
#include "esp_http_server.h"
#include "esp_system.h"
#include "ota_context.h"

static const char *TAG = "/api/system/ota/reboot";

esp_err_t ota_reboot_post_handler(httpd_req_t *req)
{
    ESP_LOGV(TAG, "POST");

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"rebooting\"}");

    /* The e-paper says "Restarting" (ota_screen_task.c): the restart waits until that screen is on the panel,
     * with a limit, so that it is not cut in the middle of its refresh. */
    ota_context_wait_restart_screen(10000);
    vTaskDelay(pdMS_TO_TICKS(200));
    esp_restart();

    return ESP_OK;
}
