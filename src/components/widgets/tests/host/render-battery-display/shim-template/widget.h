#pragma once
/* The part of widget.h that the loaders of the template and of the instance use (widget_template_loader.c, widget_json.c,
 * widget_schedule.c): the same fields, the same names, the same prototypes. The real header needs the generated widget_autogen.h, which only
 * exists after a build; a field of the real widget_t that these files start to use must be added here (the compile says so). */
#include <stdbool.h>
#include <stdint.h>
#include "cJSON.h"
#include "esp_err.h"
#include "lvgl.h"
#include "widget_config_list.h"
#include "widget_template_interval.h"
#include "widget_schedule.h"

#define WIFI_REQUIRED    (1U << 31)
#define TIMER_MASK       (~WIFI_REQUIRED)

typedef enum { WIDGET_TYPE_BATTERY_DISPLAY = 0, WIDGET_COUNT } widget_type_t;

typedef struct widget_s {
    widget_type_t   type;
    lv_obj_t        *lv_obj;
    void            *child;
    uint16_t        pos_x;
    uint16_t        pos_y;
    uint16_t        height;
    uint16_t        width;
    uint32_t        flag;
    esp_err_t       (*draw_function)(lv_obj_t *screen);
    esp_err_t       (*erase_function)(void);
    esp_err_t       (*update_function)(void);
    esp_err_t       (*update_data_function)(void);
    uint32_t        update_data_interval_ms;
    uint32_t        update_data_timestamp;
    widget_config_t *config;
    uint16_t        update_schedule_start;
    uint16_t        update_schedule_end;
} widget_t;

const char          *get_widget_type_to_string(widget_type_t type);
esp_err_t           init_widget_from_template(widget_t *widget, const char *template_path);
esp_err_t           widget_template_read(widget_type_t type, cJSON **tmpl);
bool                widget_template_is_user_setting(const cJSON *tmpl, const char *key);
void                widget_template_defaults(const cJSON *tmpl, uint32_t *interval_ms, uint16_t *schedule_start, uint16_t *schedule_end);
void                widget_apply_template(widget_t *widget, const cJSON *tmpl);
void                widget_apply_instance(widget_t *widget, const cJSON *tmpl, const cJSON *inst);
esp_err_t           widget_instance_write(const widget_t *widget, const cJSON *tmpl);
