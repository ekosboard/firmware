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

    /* The entry point of every handler that answers an API request: first call of each dispatcher and of
       every handler registered on its own. Applies the per-route, per-method rule of
       http_auth_policy.c (the exempt operations, see "Authentication" in api/openapi.yaml), and
       check_auth() for the others.
       Returns ESP_OK when the request may go on. Otherwise the error answer (401, 500) is already sent
       and the handler must return ESP_FAIL at once. */
    esp_err_t http_auth_guard(httpd_req_t *req);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /* HTTP_AUTH_H */
