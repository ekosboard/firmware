#ifndef STUB_HTTPS_REQUEST_H
#define STUB_HTTPS_REQUEST_H
#include <stddef.h>
#include "esp_err.h"
typedef struct http_header_s { const char *key; const char *value; } http_header_t;
typedef int esp_http_client_method_t;
#define HTTP_METHOD_GET 0
#define HTTP_METHOD_REPORT 99
esp_err_t https_request_raw(const char *url, int method, const http_header_t *h, int n, const char *body, int body_len,
        char **out, int *status, int *len);
esp_err_t https_get_limited(const char *url, size_t max_len, char **out_buf, int *out_status, int *out_len);
esp_err_t https_request_limited(const char *url, esp_http_client_method_t method, const http_header_t *headers,
        size_t header_count, const char *body, size_t body_len, size_t max_len, char **out_buf, int *out_status, int *out_len);
#endif
