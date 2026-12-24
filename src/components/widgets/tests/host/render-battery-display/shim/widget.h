#pragma once
/* The few fields of widget.h that battery_display.c uses (the real one needs cJSON and the ESP-IDF). */
#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"
#include "esp_err.h"
#include "widget_config_list.h"

typedef enum { WIDGET_TYPE_BATTERY_DISPLAY = 0, WIDGET_COUNT } widget_type_t;

typedef struct widget_s {
    widget_type_t   type;
    lv_obj_t        *lv_obj;
    void            *child;
    uint16_t        pos_x, pos_y, height, width;
    widget_config_t *config;
} widget_t;

esp_err_t get_widget_by_type(const widget_type_t type, widget_t **widget_info);
bool widget_is_drawn(const widget_t *widget);
