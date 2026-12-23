#include "API_system.h"
#include "http_auth.h"
#include "http_parser.h"

static const char *TAG = "api/system/config/*";

esp_err_t config_dispatcher_handler(httpd_req_t *req)
{
    if (http_auth_guard(req) != ESP_OK)
        return ESP_FAIL;

    if (req->method == HTTP_GET)
    {
        if (http_uri_is(req->uri, "/api/system/config/device-info"))
        {
            return device_info_get_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/config/ping"))
        {
            return ping_get_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/config/diagnostic"))
        {
            return diagnostic_get_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/config/timeout"))
        {
            return config_timeout_get_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/config/auth"))
        {
            return auth_get_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/config/timezone"))
        {
            return timezone_get_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/config/session"))
        {
            return config_session_get_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/config/time-format"))
        {
            return time_format_get_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/config/time"))
        {
            return time_get_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/config/touch-wake"))
        {
            return touch_wake_get_handler(req);
        }
        else
        {
            httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Endpoint not found");
            return ESP_FAIL;
        }
    }
    else if (req->method == HTTP_POST)
    {
        if (http_uri_is(req->uri, "/api/system/config/complete"))
        {
            return config_complete_post_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/config/reboot"))
        {
            return reboot_post_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/config/timeout/extend"))
        {
            return config_timeout_post_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/config/auth"))
        {
            return auth_post_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/config/timezone"))
        {
            return timezone_post_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/config/session"))
        {
            return config_session_post_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/config/time-format"))
        {
            return time_format_post_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/config/time"))
        {
            return time_post_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/config/touch-wake"))
        {
            return touch_wake_post_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/config/auth/token/regenerate"))
        {
            return auth_token_regenerate_post_handler(req);
        }
        else
        {
            httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Endpoint not found");
            return ESP_FAIL;
        }
    }
    else if (req->method == HTTP_PATCH)
    {
        if (http_uri_is(req->uri, "/api/system/config/device-info"))
        {
            return device_info_patch_handler(req);
        }
        else
        {
            httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Endpoint not found");
            return ESP_FAIL;
        }
    }
    else if (req->method == HTTP_PUT)
    {
        if (http_uri_is(req->uri, "/api/system/config/auth/token"))
        {
            return auth_token_put_handler(req);
        }
        else
        {
            httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Endpoint not found");
            return ESP_FAIL;
        }
    }
    else if (req->method == HTTP_DELETE)
    {
        httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Endpoint not found");
        return ESP_FAIL;
    }
    else
    {
        // Si aucune route ne correspond
        httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Endpoint not found");
        return ESP_FAIL;
    }
}

const httpd_uri_t config_dispatcher = {
    .uri = "/api/system/config/*",
    .method = HTTP_ANY,
    .handler = config_dispatcher_handler,
    .user_ctx = NULL
};

void register_config_dispatcher_uri(httpd_handle_t server)
{
    httpd_register_uri_handler(server, &config_dispatcher);
}

void unregister_config_dispatcher_uri(httpd_handle_t server)
{
    httpd_unregister_uri_handler(server, config_dispatcher.uri, HTTP_ANY);
}

