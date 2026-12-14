#pragma once
/* The few things of UI.h that the side bar uses. */
#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"
#include "widget.h"
#include "font.h"

#define MAX_SCREEN 3

typedef struct screen_s {
    uint8_t             id;
    lv_obj_t            *lv_screen;
    widget_node_t       *widget_display_list;
} screen_t;

typedef struct display_s {
    lv_display_t        *lv_display;
    screen_t            screen[MAX_SCREEN];
    uint8_t             active_screen;
} display_t;

display_t *get_main_display(void);
bool lvgl_lock(int timeout_ms);
void lvgl_unlock(void);
