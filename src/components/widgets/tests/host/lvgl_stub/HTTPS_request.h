#ifndef STUB_HTTPS_REQUEST_H
#define STUB_HTTPS_REQUEST_H
#include "esp_err.h"
typedef struct http_header_s { const char *key; const char *value; } http_header_t;
#define HTTP_METHOD_REPORT 99
esp_err_t https_request_raw(const char *url, int method, const http_header_t *h, int n, const char *body, int body_len,
        char **out, int *status, int *len);
#endif
