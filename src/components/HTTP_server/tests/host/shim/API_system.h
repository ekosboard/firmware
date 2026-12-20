/* Host shim of API_system.h: the prototypes of the handlers under test. */
#ifndef SHIM_API_SYSTEM_H
#define SHIM_API_SYSTEM_H

#include "HTTP_server.h"

esp_err_t wifi_credentials_post_handler(httpd_req_t *req);
esp_err_t wifi_switch_post_handler(httpd_req_t *req);

#endif
