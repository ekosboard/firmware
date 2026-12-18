#pragma once
#include <stddef.h>
#include "esp_err.h"
typedef struct http_header_s { const char *key; const char *value; } http_header_t;
typedef int esp_http_client_method_t;
#define HTTP_METHOD_GET 0
esp_err_t https_request_limited(const char *url, esp_http_client_method_t method, const http_header_t *headers,
        size_t header_count, const char *body, size_t body_len, size_t max_len, char **out_buf, int *out_status, int *out_len);
