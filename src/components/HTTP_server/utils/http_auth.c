#include "http_auth.h"
#include "http_auth_policy.h"
#include "nvs_auth.h"
#include "esp_log.h"
#include "http_parser.h"
#include <string.h>

static const char *TAG = "http_auth";

esp_err_t check_auth(httpd_req_t *req)
{
    auth_mode_t mode;
    esp_err_t err = nvs_auth_config_get_mode(&mode);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Failed to read auth mode: %s", esp_err_to_name(err));
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Auth error");
        return ESP_FAIL;
    }

    if (mode == AUTH_MODE_DISABLED)
        return ESP_OK;

    char auth_header[128];
    if (httpd_req_get_hdr_value_str(req, "Authorization", auth_header, sizeof(auth_header)) != ESP_OK)
    {
        httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "Missing token");
        return ESP_FAIL;
    }

    if (strncmp(auth_header, "Bearer ", 7) != 0)
    {
        httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "Invalid token format");
        return ESP_FAIL;
    }

    char stored_token[65];
    err = nvs_auth_config_get_token(stored_token, sizeof(stored_token));
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Failed to read token: %s", esp_err_to_name(err));
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Auth error");
        return ESP_FAIL;
    }

    if (strcmp(auth_header + 7, stored_token) != 0)
    {
        httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "Invalid token");
        return ESP_FAIL;
    }

    return ESP_OK;
}

static http_auth_method_t method_of(const httpd_req_t *req)
{
    switch (req->method)
    {
        case HTTP_GET:  return HTTP_AUTH_METHOD_GET;
        case HTTP_POST: return HTTP_AUTH_METHOD_POST;
        case HTTP_PUT:  return HTTP_AUTH_METHOD_PUT;
        default:        return HTTP_AUTH_METHOD_OTHER;
    }
}

esp_err_t http_auth_guard(httpd_req_t *req)
{
    switch (http_auth_policy_for(req->uri, method_of(req)))
    {
        case HTTP_AUTH_OPEN:
            return ESP_OK;

        case HTTP_AUTH_TOKEN_REQUIRED:
        default:
            return check_auth(req);
    }
}
