#ifndef HTTP_SERVER_H
#define HTTP_SERVER_H

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <esp_log.h>
#include <nvs_flash.h>
#include <sys/param.h>
#include "esp_tls_crypto.h"
#include <esp_http_server.h>
#include "esp_event.h"
#include "esp_tls.h"
#include "esp_check.h"
#include "nvs.h"
#include "cJSON.h"
#include "json_limits.h"
#include "http_body.h"
#include "http_route.h"
#include "http_validate.h"
#include <esp_system.h>
#include "esp_err.h"

#include "wifi.h"
#include "filesystem_interface.h"
#include "EPD.h"
#include "UI.h"

#include "API_system.h"
#include "API_ui.h"


#define BUF_SIZE            1024
#define MAX_WIDGETS_QUEUE   4

#ifdef __cplusplus
extern "C" {
#endif

    ////////////////////////////////////////////////////////////////////////////////
    //  HTTP_SERVER MAIN
    ////////////////////////////////////////////////////////////////////////////////
    void            http_server(void *pvParameters);
    esp_err_t       stop_webserver(void);
    httpd_handle_t  get_server_handler(void);

    ////////////////////////////////////////////////////////////////////////////////
    //  QUEUE
    ////////////////////////////////////////////////////////////////////////////////
    esp_err_t   init_widget_update_queue(void);
    void        delete_widget_update_queue(void);
    esp_err_t   push_widget_update_queue(widget_update_t *widget);
    esp_err_t   pop_widget_update_queue(widget_update_t *widget);
    /* Same, waiting at most `timeout_ms` (portMAX_DELAY: for ever). ESP_ERR_TIMEOUT when nothing came. */
    esp_err_t   pop_widget_update_queue_wait(widget_update_t *widget, uint32_t timeout_ms);

    ////////////////////////////////////////////////////////////////////////////////
    //  UTILS
    ////////////////////////////////////////////////////////////////////////////////
    esp_err_t   get_json_object_item(cJSON *json, const char *key, cJSON **item);
    esp_err_t   get_json_string_item(cJSON *json, const char *key, cJSON **item, const char **string_value);
    esp_err_t   get_json_number_item(cJSON *json, const char *key, cJSON **item, int *number_value);
    /* Every body that comes from a client is parsed with json_parse_limited() (json_limits.h), never cJSON_Parse(). */
    /* Reads the whole body into a new buffer (the caller frees it), refusing more than max_len (HTTP_BODY_MAX_*) and giving up on
     * a client that stalls: see http_body.h. http_body_recv_all() reads len bytes into a buffer of the caller's. Both send the
     * error answer themselves. */
    esp_err_t   read_http_request_content(httpd_req_t *req, char **content, size_t max_len);
    esp_err_t   http_body_recv_all(httpd_req_t *req, char *buf, size_t len);
    /* The `?screen=N` of the query string, 0 when absent; a bad one answers 400 and returns ESP_FAIL (see http_query.c). */
    esp_err_t   http_query_screen_id(httpd_req_t *req, uint8_t *screen_id);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif
