/* Host shim of the HTTP_server.h of the component: what the handlers under test take from it, nothing of the ESP-IDF
 * (wifi, LVGL, EPD, NVS...). It shadows the real one because tests/host/shim comes first in the include path. */
#ifndef SHIM_HTTP_SERVER_H
#define SHIM_HTTP_SERVER_H

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/param.h>
#include <sys/types.h>
#include "esp_log.h"
#include "esp_err.h"
#include "esp_http_server.h"
#include "cJSON.h"
#ifndef OLD_TREE            /* -DOLD_TREE: the handlers of `dev` before the hardening (replay-old.sh) */
#include "json_limits.h"
#include "http_body.h"
#include "http_validate.h"
#endif

#define BUF_SIZE            1024

#ifdef OLD_TREE
esp_err_t   read_http_request_content(httpd_req_t *req, char **content);
#else
esp_err_t   read_http_request_content(httpd_req_t *req, char **content, size_t max_len);
esp_err_t   http_body_recv_all(httpd_req_t *req, char *buf, size_t len);
esp_err_t   http_query_screen_id(httpd_req_t *req, uint8_t *screen_id);
#endif

/* what filesystem_interface.h declares for the Wi-Fi handlers */
esp_err_t   nvs_wifi_write_credential(char *ssid, char *password);

/* The test counts the allocations of the reader: calloc() of the file under test goes through this hook. */
void        *shim_calloc(size_t n, size_t size);
#define calloc(n, size) shim_calloc((n), (size))

#endif
