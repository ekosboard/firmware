#include "API_system.h"
#include "http_auth.h"
#include "http_parser.h"

static const char *TAG = "/api/system/ota/*";

esp_err_t ota_dispatcher_handler(httpd_req_t *req)
{
    if (http_auth_guard(req) != ESP_OK)
        return ESP_FAIL;

    if (req->method == HTTP_GET)
    {
        if (http_uri_is(req->uri, "/api/system/ota/info"))
        {
            return ota_info_get_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/ota/status"))
        {
            return ota_status_get_handler(req);
        }
        else
        {
            httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Endpoint not found");
            return ESP_FAIL;
        }
    }
    else if (req->method == HTTP_POST)
    {
        if (http_uri_is(req->uri, "/api/system/ota/start"))
        {
            return ota_start_post_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/ota/upload"))
        {
            return ota_upload_post_handler(req);

        }
        else if (http_uri_is(req->uri, "/api/system/ota/commit"))
        {
            return ota_commit_post_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/ota/abort"))
        {
            return ota_abort_post_handler(req);
        }
        else if (http_uri_is(req->uri, "/api/system/ota/reboot"))
        {
            return ota_reboot_post_handler(req);
        }
        else
        {
            httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Endpoint not found");
            return ESP_FAIL;
        }
    }
    else if (req->method == HTTP_PATCH)
    {
        httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Endpoint not found");
        return ESP_FAIL;
    }
    else if (req->method == HTTP_PUT)
    {
        httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Endpoint not found");
        return ESP_FAIL;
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

const httpd_uri_t ota_dispatcher = {
    .uri = "/api/system/ota/*",
    .method = HTTP_ANY,
    .handler = ota_dispatcher_handler,
    .user_ctx = NULL
};

void register_ota_dispatcher_uri(httpd_handle_t server)
{
    httpd_register_uri_handler(server, &ota_dispatcher);
}

void unregister_ota_dispatcher_uri(httpd_handle_t server)
{
    httpd_unregister_uri_handler(server, ota_dispatcher.uri, HTTP_ANY);
}
