#include "API_system.h"
#include "nvs_auth.h"

static const char *TAG = "api/system/config/auth/token";

/* PUT /api/system/config/auth/token — définit un token custom {"token": "..."} */
esp_err_t auth_token_put_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "PUT");

    char buf[128];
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

    cJSON *token_json = cJSON_GetObjectItem(body, "token");
    if (!cJSON_IsString(token_json))
    {
        cJSON_Delete(body);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing or invalid token");
        return ESP_FAIL;
    }

    const char *token = token_json->valuestring;
    if (strlen(token) < 8)
    {
        cJSON_Delete(body);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Token too short (min 8 chars)");
        return ESP_FAIL;
    }
    if (strlen(token) > 64)
    {
        cJSON_Delete(body);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Token too long (max 64 chars)");
        return ESP_FAIL;
    }

    esp_err_t err = nvs_auth_config_set_token(token);
    cJSON_Delete(body);
    if (err != ESP_OK)
    {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, NULL);
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;
}

/* POST /api/system/config/auth/token/regenerate — génère un nouveau token aléatoire */
esp_err_t auth_token_regenerate_post_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "/regenerate POST");

    esp_err_t err = nvs_auth_config_regenerate_token();
    if (err != ESP_OK)
    {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, NULL);
        return ESP_FAIL;
    }

    char new_token[65];
    err = nvs_auth_config_get_token(new_token, sizeof(new_token));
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

    cJSON_AddStringToObject(response, "token", new_token);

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
