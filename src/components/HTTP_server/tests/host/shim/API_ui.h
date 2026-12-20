/* Host shim of API_ui.h: the prototypes of the handlers under test (the real one pulls in the whole HTTP server). */
#ifndef SHIM_API_UI_H
#define SHIM_API_UI_H

#include "HTTP_server.h"

esp_err_t post_active_screen_handler(httpd_req_t *req);
esp_err_t post_refresh_screen_handler(httpd_req_t *req);
esp_err_t post_screen_schedule_handler(httpd_req_t *req);

#endif
