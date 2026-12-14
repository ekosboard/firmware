#include "API_system.h"
#include "HTTP_server.h"
#include "freertos/idf_additions.h"
#include "freertos/projdefs.h"
#include "http_parser.h"

static const char *TAG = "/api/system/wifi/connect";

/* Handles an HTTP PUT request to start the Wi-Fi connection in Station mode (STA) with the saved network. */
/* The answer is sent before the attempt starts and the handler does not wait for its result (it used to */
/* block the HTTP server for up to ~25 s): the result is read with GET /api/system/wifi/status. */
/* @Return Values: */
/* - ESP_OK if the attempt was started (or the station is already connected to the saved network). */
/* - ESP_FAIL if no network is saved (400) or the Wi-Fi driver refused to start the attempt. */
esp_err_t       wifi_connect_put_handler(httpd_req_t *req)
{
    ESP_LOGV(TAG, "PUT");

    esp_err_t err = wifi_connect_prepare();
    if (err == ESP_ERR_NOT_FOUND)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "no saved credentials");
        return ESP_FAIL;
    }
    if (err != ESP_OK)
    {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "the Wi-Fi driver refused the saved network");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"connecting\"}");

    /* Lets the answer leave before the radio may change channel (AP+STA during the setup). */
    vTaskDelay(pdMS_TO_TICKS(200));

    err = wifi_connect_begin();
    if (err != ESP_OK)
    {
        /* The answer is gone already: the reason is in the log and GET /api/system/wifi/status says failed. */
        ESP_LOGE(TAG, "connection attempt not started: %s", esp_err_to_name(err));
        return ESP_FAIL;
    }

    return ESP_OK;
}

const httpd_uri_t wifi_connect = {
    .uri        = "/api/system/wifi/connect",
    .method     = HTTP_PUT,
    .handler    = wifi_connect_put_handler,
    .user_ctx   = NULL
};

void            register_wifi_connect_uri(httpd_handle_t server)
{
    httpd_register_uri_handler(server, &wifi_connect);
}

void            unregister_wifi_connect_uri(httpd_handle_t server)
{
    httpd_unregister_uri_handler(server, wifi_connect.uri, HTTP_PUT);
}
