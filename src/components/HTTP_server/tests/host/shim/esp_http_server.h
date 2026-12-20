/* Host shim of esp_http_server.h: the request, the answers and the body reads of tests/host/test_handlers.c. The functions
 * are defined by the test (it is the "client" and the "server" at once). Values follow ESP-IDF 6.0.1. */
#ifndef SHIM_ESP_HTTP_SERVER_H
#define SHIM_ESP_HTTP_SERVER_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include "esp_err.h"
#include "http_parser.h"

typedef void *httpd_handle_t;

typedef struct httpd_req
{
    int         method;
    const char  *uri;
    size_t      content_len;
    void        *aux;           /* the fake client of the test */
} httpd_req_t;

typedef enum
{
    HTTPD_400_BAD_REQUEST = 400,
    HTTPD_401_UNAUTHORIZED = 401,
    HTTPD_404_NOT_FOUND = 404,
    HTTPD_408_REQ_TIMEOUT = 408,
    HTTPD_500_INTERNAL_SERVER_ERROR = 500,
    HTTPD_501_METHOD_NOT_IMPLEMENTED = 501,
} httpd_err_code_t;

typedef struct httpd_uri
{
    const char  *uri;
    int         method;
    esp_err_t   (*handler)(httpd_req_t *r);
    void        *user_ctx;
} httpd_uri_t;

#define HTTPD_SOCK_ERR_FAIL     (-1)
#define HTTPD_SOCK_ERR_INVALID  (-2)
#define HTTPD_SOCK_ERR_TIMEOUT  (-3)
#define HTTPD_RESP_USE_STRLEN   (-1)

int         httpd_req_recv(httpd_req_t *r, char *buf, size_t buf_len);
esp_err_t   httpd_resp_send_err(httpd_req_t *req, httpd_err_code_t error, const char *usr_msg);
esp_err_t   httpd_resp_set_type(httpd_req_t *r, const char *type);
esp_err_t   httpd_resp_set_status(httpd_req_t *r, const char *status);
esp_err_t   httpd_resp_set_hdr(httpd_req_t *r, const char *field, const char *value);
esp_err_t   httpd_resp_sendstr(httpd_req_t *r, const char *str);
esp_err_t   httpd_resp_send(httpd_req_t *r, const char *buf, ssize_t buf_len);
esp_err_t   httpd_req_get_url_query_str(httpd_req_t *r, char *buf, size_t buf_len);
esp_err_t   httpd_query_key_value(const char *qry, const char *key, char *val, size_t val_size);
esp_err_t   httpd_register_uri_handler(httpd_handle_t handle, const httpd_uri_t *uri_handler);
esp_err_t   httpd_unregister_uri_handler(httpd_handle_t handle, const char *uri, int method);

#endif
