#pragma once
/* The few fields of widget.h that the clock uses (the real one needs cJSON and the ESP-IDF). */
#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"
#include "esp_err.h"
#include "widget_autogen.h"
#include "widget_config_list.h"

typedef struct widget_s {
    widget_type_t   type;
    lv_obj_t        *lv_obj;
    void            *child;
    uint16_t        pos_x, pos_y, height, width;
    widget_config_t *config;
} widget_t;

#include <time.h>
bool widget_schedule_time_is_synced(void);
time_t widget_schedule_display_time(void);

esp_err_t get_widget_by_type(const widget_type_t type, widget_t **widget_info);
