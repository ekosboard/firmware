#ifndef JSON_VALUE_H
#define JSON_VALUE_H

#include "esp_err.h"
#include "json_value_logic.h"
#include "misc/lv_types.h"

#define JSON_VALUE_FILE_PATH "json_value.json"

/* Config keys: label_k, url_k (secret), path_k, unit_k for k = 1 to 4, then decimals and authorization (secret): see
 * json_value_logic.h and littlefs/template/json_value.json. */

/* What one row says, kept so that the drawing can be redone (a resize) without a request. The data side of the widget
 * fills it; the drawing side (view_render in json_value.c) reads it and nothing else: restyling the widget touches the
 * drawing only. */
typedef struct json_value_row_s {
    char    label[JV_LABEL_MAX + 1];
    char    unit[JV_UNIT_MAX + 1];
    char    text[JV_TEXT_MAX];          /* the value, or the words of a state */
    bool    is_state;                   /* `text` is a state ("Path not found", "--"), not a value: no unit is shown */
} json_value_row_t;

/* The child of the widget (widget->child). */
typedef struct json_value_s {
    lv_obj_t            *content;       /* inside the box, emptied and rebuilt at each drawing */
    uint8_t             rows;           /* 0: only `notice` is shown */
    json_value_row_t    row[JV_LINES];
    char                notice[JV_TEXT_MAX];    /* what the whole widget says when there is no row ("No address") */
} json_value_t;

#ifdef __cplusplus
extern "C" {
#endif

    esp_err_t widget_json_value_draw(lv_obj_t *screen);
    esp_err_t widget_json_value_erase(void);
    esp_err_t widget_json_value_update(void);
    esp_err_t widget_json_value_update_data(void);

#ifdef __cplusplus
}
#endif

#endif
