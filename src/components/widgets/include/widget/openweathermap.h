#ifndef OPENWEATHERMAP_H
#define OPENWEATHERMAP_H

#include "esp_err.h"
#include "misc/lv_types.h"

#define OPENWEATHERMAP_FILE_PATH "openweathermap.json"

#ifdef __cplusplus
extern "C" {
#endif

    esp_err_t   widget_openweathermap_draw(lv_obj_t *screen);
    esp_err_t   widget_openweathermap_erase(void);
    esp_err_t   widget_openweathermap_update(void);
    esp_err_t   widget_openweathermap_update_data(void);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif
