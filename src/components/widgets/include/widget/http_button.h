#ifndef HTTP_BUTTON_H
#define HTTP_BUTTON_H

#include "esp_err.h"
#include "misc/lv_types.h"

#define HTTP_BUTTON_FILE_PATH "http_button.json"

#ifdef __cplusplus
extern "C" {
#endif

    esp_err_t   widget_http_button_draw(lv_obj_t *screen);
    esp_err_t   widget_http_button_erase(void);
    esp_err_t   widget_http_button_update(void);
    esp_err_t   widget_http_button_update_data(void);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif
