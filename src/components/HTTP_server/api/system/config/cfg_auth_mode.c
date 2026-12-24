#include "API_system.h"
#include "nvs_auth.h"

static const char *TAG = "api/system/config/auth";

/* GET /api/system/config/auth — retourne le mode actuel */
esp_err_t auth_get_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "GET");

    auth_mode_t mode;
    esp_err_t err = nvs_auth_config_get_mode(&mode);
    if (err != ESP_OK)
    {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, NULL);
        return ESP_FAIL;
    }

    cJSON *response = cJSON_CreateObject();
    if (response == NULL)
    {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, NULL);
        return ESP_FAIL;
    }

    cJSON_AddStringToObject(response, "mode", mode == AUTH_MODE_ENABLED ? "enabled" : "disabled");

    if (mode == AUTH_MODE_DISABLED)
    {
        char token[65];
        if (nvs_auth_config_get_token(token, sizeof(token)) == ESP_OK)
            cJSON_AddStringToObject(response, "token", token);
    }

    char *response_str = cJSON_Print(response);
    cJSON_Delete(response);
    if (response_str == NULL)
    {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, NULL);
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, response_str, strlen(response_str));
    free(response_str);
    return ESP_OK;
}

/* POST /api/system/config/auth — change le mode {"mode": "enabled"|"disabled"} */
esp_err_t auth_post_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "POST");

    char buf[64];
    int ret = httpd_req_recv(req, buf, sizeof(buf) - 1);
    if (ret <= 0)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Empty body");
        return ESP_FAIL;
    }
    buf[ret] = '\0';

    cJSON *body = json_parse_limited(buf);
    if (body == NULL)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }

    cJSON *mode_json = cJSON_GetObjectItem(body, "mode");
    if (!cJSON_IsString(mode_json))
    {
        cJSON_Delete(body);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing or invalid mode");
        return ESP_FAIL;
    }

    auth_mode_t mode;
    if (strcmp(mode_json->valuestring, "enabled") == 0)
        mode = AUTH_MODE_ENABLED;
    else if (strcmp(mode_json->valuestring, "disabled") == 0)
        mode = AUTH_MODE_DISABLED;
    else
    {
        cJSON_Delete(body);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid mode value");
        return ESP_FAIL;
    }
    cJSON_Delete(body);

    esp_err_t err = nvs_auth_config_set_mode(mode);
    if (err != ESP_OK)
    {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, NULL);
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}
