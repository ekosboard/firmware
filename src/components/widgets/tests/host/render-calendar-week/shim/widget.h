#pragma once
/* The few fields of widget.h that the calendar widgets use (the real one needs cJSON and the ESP-IDF). */
#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"
#include "esp_err.h"
#include "widget_autogen.h"
#include "widget_config_list.h"
#include "widget_schedule.h"

typedef struct widget_s {
    widget_type_t   type;
    lv_obj_t        *lv_obj;
    void            *child;
    uint16_t        pos_x, pos_y, height, width;
    widget_config_t *config;
    uint32_t        update_data_timestamp;
} widget_t;

esp_err_t get_widget_by_type(const widget_type_t type, widget_t **widget_info);
