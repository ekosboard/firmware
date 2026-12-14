#ifndef METEO_H
#define METEO_H

#include "esp_err.h"
#include "misc/lv_types.h"

#define METEO_FILE_PATH "meteo.json"

#ifdef __cplusplus
extern "C" {
#endif

    esp_err_t   widget_meteo_draw(lv_obj_t *screen);
    esp_err_t   widget_meteo_erase(void);
    esp_err_t   widget_meteo_update(void);
    esp_err_t   widget_meteo_update_data(void);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif
