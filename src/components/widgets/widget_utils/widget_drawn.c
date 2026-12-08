#include "widget.h"
#include <stddef.h>

bool widget_is_drawn(const widget_t *widget)
{
    return widget != NULL && widget->lv_obj != NULL && widget->child != NULL;
}

esp_err_t widget_run_update_data(widget_t *widget)
{
    if (!widget_is_drawn(widget) || widget->update_data_function == NULL)
        return ESP_ERR_INVALID_STATE;

    return widget->update_data_function();
}
