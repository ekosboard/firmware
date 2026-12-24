#include "API_ui.h"
#include "esp_err.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "http_auth.h"
#include "http_parser.h"
#include <string.h>

static const char *TAG = "api/ui/screens*";

esp_err_t screens_dispatcher_handler(httpd_req_t *req)
{
    if (http_auth_guard(req) != ESP_OK)
        return ESP_FAIL;

    if (req->method == HTTP_GET)
    {
        if (http_uri_is(req->uri, "/api/ui/screens"))
        {
            return get_screens_handler(req);
        }
        else if (http_uri_has_prefix(req->uri, "/api/ui/screens/layout"))
        {
            return get_screens_layout_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/ui/screens/active"))
        {
            return get_active_screen_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/ui/screens/schedule"))
        {
            return get_screen_schedule_handler(req);
        }
        else
        {
            httpd_resp_send_err(req, HTTPD_501_METHOD_NOT_IMPLEMENTED, NULL);
            return ESP_FAIL;
        }
    }
    else if (req->method == HTTP_POST)
    {
        if (http_uri_is(req->uri, "/api/ui/screens/active"))
        {
            return post_active_screen_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/ui/screens/refresh"))
        {
            return post_refresh_screen_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/ui/screens/create"))
        {
            httpd_resp_send_err(req, HTTPD_501_METHOD_NOT_IMPLEMENTED, NULL);
            return ESP_FAIL;
        }
        else if (http_uri_is(req->uri, "/api/ui/screens/schedule"))
        {
            return post_screen_schedule_handler(req);
        }
        else
        {
            httpd_resp_send_err(req, HTTPD_501_METHOD_NOT_IMPLEMENTED, NULL);
            return ESP_FAIL;
        }
    }
    else if (req->method == HTTP_DELETE)
    {
        if (http_uri_is(req->uri, "/api/ui/screens/delete"))
        {
            httpd_resp_send_err(req, HTTPD_501_METHOD_NOT_IMPLEMENTED, NULL);
            return ESP_FAIL;
        }
        else
        {
            httpd_resp_send_err(req, HTTPD_501_METHOD_NOT_IMPLEMENTED, NULL);
            return ESP_FAIL;
        }
    }
    else
    {
        // Si aucune route ne correspond
        httpd_resp_send_err(req, HTTPD_501_METHOD_NOT_IMPLEMENTED, NULL);
        return ESP_FAIL;
    }
}

const httpd_uri_t screens_dispatcher = {
    .uri        = "/api/ui/screens*",
    .method     = HTTP_ANY,
    .handler    = screens_dispatcher_handler,
    .user_ctx   = NULL
};

void register_screens_dispatcher_uri(httpd_handle_t server)
{
    httpd_register_uri_handler(server, &screens_dispatcher);
}

void unregister_screens_dispatcher_uri(httpd_handle_t server)
{
    httpd_unregister_uri_handler(server, screens_dispatcher.uri, HTTP_ANY);
}

