#ifndef STUB_WIDGET_H
#define STUB_WIDGET_H
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "lvgl_stub.h"
#include "widget_autogen.h"
#include "widget_config_list.h"
typedef struct widget_s {
    widget_type_t   type;
    lv_obj_t        *lv_obj;
    void            *child;
    uint16_t        pos_x, pos_y, height, width;
    widget_config_t *config;
    uint32_t        update_data_timestamp;
    esp_err_t       (*update_data_function)(void);
} widget_t;
esp_err_t get_widget_by_type(const widget_type_t type, widget_t **widget_info);
bool widget_is_drawn(const widget_t *widget);
esp_err_t widget_run_update_data(widget_t *widget);
#endif
