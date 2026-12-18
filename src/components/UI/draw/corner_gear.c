#include "corner_gear.h"

#include "UI.h"
#include "font.h"
#include "icons.h"
#include "esp_log.h"

static const char *TAG = "CORNER_GEAR";

/* Only the task of the state machine touches it, under the LVGL lock. */
static lv_obj_t *s_gear;

bool corner_gear_show(int lock_ms)
{
    if (!lvgl_lock(lock_ms))
    {
        ESP_LOGW(TAG, "LVGL busy: the corner gear is not drawn");
        return false;
    }
    if (s_gear == NULL)
    {
        lv_obj_t *top = lv_layer_top();
        const int32_t x = lv_display_get_horizontal_resolution(NULL) - CORNER_GEAR_MARGIN - CORNER_GEAR_SIZE;

        lv_obj_t *box = lv_obj_create(top);
        lv_obj_remove_style_all(box);                   /* the theme adds a border, padding and a radius */
        lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_pos(box, x, CORNER_GEAR_MARGIN);
        lv_obj_set_size(box, CORNER_GEAR_SIZE, CORNER_GEAR_SIZE);
        lv_obj_set_style_bg_color(box, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(box, lv_color_black(), 0);
        lv_obj_set_style_border_width(box, 2, 0);
        lv_obj_set_style_border_opa(box, LV_OPA_COVER, 0);

        /* The glyph goes in before the font: a new label holds LVGL's default text ("Text"), the icon fonts have no 'T'
         * and are their own fallback, so changing the font while that text is there never ends (as in side_bar.c). */
        lv_obj_t *glyph = lv_label_create(box);
        lv_obj_remove_style_all(glyph);
        lv_label_set_text(glyph, ICON_SYSTEM_GEAR);
        lv_obj_set_style_text_font(glyph, &symbol_nerdfont_28, 0);
        lv_obj_set_style_text_color(glyph, lv_color_black(), 0);
        lv_label_set_long_mode(glyph, LV_LABEL_LONG_CLIP);
        lv_obj_center(glyph);

        s_gear = box;
    }
    lvgl_unlock();
    return true;
}

bool corner_gear_hide(int lock_ms)
{
    bool deleted = false;

    if (s_gear == NULL)
        return false;
    if (!lvgl_lock(lock_ms))
    {
        ESP_LOGW(TAG, "LVGL busy: the corner gear stays until the next full refresh");
        return false;
    }
    if (s_gear != NULL)
    {
        lv_obj_delete(s_gear);                          /* invalidates its area; the children go with it */
        s_gear = NULL;
        deleted = true;
    }
    lvgl_unlock();
    return deleted;
}
