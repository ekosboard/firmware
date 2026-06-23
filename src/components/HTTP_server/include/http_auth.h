#ifndef HTTP_AUTH_H
#define HTTP_AUTH_H

#include "esp_err.h"
#include "esp_http_server.h"

#ifdef __cplusplus
extern "C" {
#endif

    /* Checks Bearer token authentication for a request.
       Returns ESP_OK if auth is disabled or token is valid.
       Sends 401 and returns ESP_FAIL otherwise. */
    esp_err_t check_auth(httpd_req_t *req);

    /* Returns true if the URI is exempt from authentication. */
    bool is_open_route(const char *uri);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /* HTTP_AUTH_H */
