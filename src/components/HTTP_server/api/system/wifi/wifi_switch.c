#include "HTTP_server.h"
#include "esp_http_server.h"
#include "freertos/idf_additions.h"
#include "wifi_switch.h"

static QueueHandle_t wifi_switch_queue;

esp_err_t wifi_switch_post_handler(httpd_req_t *req)
{
    char *content = NULL;
    if (read_http_request_content(req, &content, HTTP_BODY_MAX_SMALL) != ESP_OK)
        return ESP_FAIL;

    cJSON *root = json_parse_limited(content);
    free(content);      /* the body was never freed, on any path */
    if (!root)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "invalid json");
        return ESP_FAIL;
    }

    cJSON *ssid_json = cJSON_GetObjectItem(root, "ssid");
    cJSON *pass_json = cJSON_GetObjectItem(root, "password");
    if (!ssid_json || !pass_json)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "missing ssid/password");
        cJSON_Delete(root);
        return ESP_FAIL;
    }
    /* Present but not a string: its valuestring is NULL and strncpy() below panicked the board. */
    if (json_get_string(ssid_json) == NULL || json_get_string(pass_json) == NULL)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "ssid and password must be strings");
        cJSON_Delete(root);
        return ESP_FAIL;
    }

    /* Never cut: strncpy() below used to keep the first 32 bytes of a longer SSID and connect to another network, or to none. */
    const char *why = NULL;
    if (!http_wifi_credentials_check(ssid_json->valuestring, pass_json->valuestring, &why))
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, why);
        cJSON_Delete(root);
        return ESP_FAIL;
    }

    wifi_switch_request_t req_data = {0};
    strncpy(req_data.ssid, ssid_json->valuestring, sizeof(req_data.ssid)-1);
    strncpy(req_data.pass, pass_json->valuestring, sizeof(req_data.pass)-1);

    cJSON_Delete(root);

    httpd_resp_set_status(req, "202 Accepted");
    /* httpd_resp_send(req, NULL, 0); */
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"switching\"}");

    push_wifi_switch_queue(req_data);

    return ESP_OK;
}
