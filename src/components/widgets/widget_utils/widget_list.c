#include "UI.h"
#include "esp_err.h"
#include "esp_log.h"
#include "filesystem_interface.h"
#include "widget.h"
#include "widget_config_list.h"
#include <stdlib.h>
#include <string.h>

/* static widget_t widget_info_list[WIDGET_COUNT]; */
/* static uint8_t size_widget_info_list; */


/* Initializes the widget information list with predefined widgets */
/* @Parameters: */
/*     - None */
/* @Return: */
/*     - None */
/* void init_widget_list(void) */
/* { */
/*     uint8_t index = 0; */
/*     mount_lfs(); */

/* #ifdef CONFIG_WIDGET_STATUS_BAR */
/*     widget_info_list[index] = (widget_t) { */
/*         .type = WIDGET_TYPE_STATUS_BAR, */
/*             .lv_obj = NULL, */
/*             .child = NULL, */
/*             .draw_function = widget_status_bar_draw, */
/*             .erase_function = widget_status_bar_erase, */
/*             .update_function = widget_status_bar_update, */
/*             .update_data_function = widget_status_bar_update_data, */
/*             .update_data_timestamp = 0, */
/*             .config = NULL */
/*     }; */
/*     init_widget_from_template(&widget_info_list[index++], STATUS_BAR_FILE_PATH); */
/* #endif */

/* #ifdef CONFIG_WIDGET_SENSOR_BME680 */
/*     widget_info_list[index] = (widget_t) { */
/*         WIDGET_TYPE_SENSOR_BME680, */
/*             NULL, */
/*             NULL, */
/*             0, */
/*             100, */
/*             20, */
/*             100, */
/*             0, */
/*             .draw_function = widget_sensor_BME680_draw, */
/*             widget_sensor_BME680_erase, */
/*             widget_sensor_BME680_update, */
/*             widget_sensor_BME680_update_data, */
/*             (3 * 60 * 1000), */
/*             0, */
/*             .config = NULL */
/*     }; */
/*     init_widget_from_template(&widget_info_list[index++], SENSOR_BME680_FILE_PATH); */
/* #endif */

/* #ifdef CONFIG_WIDGET_DAY_WEATHER */
/*     widget_info_list[index] = (widget_t) { */
/*         .type =WIDGET_TYPE_DAY_WEATHER, */
/*             .lv_obj = NULL, */
/*             .child = NULL, */
/*             .flag = WIFI_REQUIRED, */
/*             .draw_function = widget_day_weather_draw, */
/*             .erase_function = widget_day_weather_erase, */
/*             .update_function = widget_day_weather_update, */
/*             .update_data_function = widget_day_weather_update_data, */
/*             .update_data_timestamp = 0, */
/*             .config = NULL */
/*     }; */
/*     init_widget_from_template(&widget_info_list[index++], DAY_WEATHER_FILE_PATH); */
/* #endif */

/*     unmount_lfs(); */
/*     for (uint8_t i = index; i < WIDGET_COUNT; i++) */
/*     { */
/*         widget_info_list[i] = (widget_t) {0}; */
/*     } */

/*     size_widget_info_list = index; */
/* } */


/* Retrieves the widget information list */
/* @Parameters: */
/*     - size: Pointer to store the number of active widgets in the list. */
/* @Return: */
/*     - Pointer to the widget_info_list array containing widget information. */
const widget_t *get_widget_list(uint8_t *size)
{
    if (size)
        *size = size_widget_info_list;
    return widget_info_list;
}

/* Searches for widget information by ID in the widget list */
/* @Parameters: */
/*     - id: The unique identifier for the widget to search. */
/*     - widget_info: Pointer to store the widget information if found. */
/* @Return: */
/*     - ESP_OK: Widget with the specified ID found and info retrieved. */
/*     - ESP_ERR_NOT_FOUND: Widget ID not found in the list. */
esp_err_t get_widget_by_id(const char *id, const widget_t **widget_info)
{
    for (uint8_t i = 0; i < size_widget_info_list; i++)
    {
        if (check_widget_type_by_id(id, widget_info_list[i].type))
        {
            *widget_info = &widget_info_list[i];
            return ESP_OK;
        }
    }
    return ESP_ERR_NOT_FOUND;
}

/* Searches for widget information by TYPE in the widget list */
/* @Parameters: */
/*     - type: The unique identifier for the widget to search. */
/*     - widget_info: Pointer to store the widget information if found. */
/* @Return: */
/*     - ESP_OK: Widget with the specified type found and info retrieved. */
/*     - ESP_ERR_NOT_FOUND: Widget type not found in the list. */
esp_err_t get_widget_by_type(const widget_type_t type, widget_t **widget_info)
{
    for (uint8_t i = 0; i < size_widget_info_list; i++)
    {
        if (type == widget_info_list[i].type)
        {
            *widget_info = &widget_info_list[i];
            return ESP_OK;
        }
    }
    return ESP_ERR_NOT_FOUND;
}

/* Searches for widget information by NAME (the widget_type string, e.g. "day_weather") */
/* @Parameters: */
/*     - widget_type_name: The widget_type string, as in the template file name and in the API. */
/*     - widget_info: Pointer to store the widget information if found. */
/* @Return: */
/*     - ESP_OK: Widget found. */
/*     - ESP_ERR_NOT_FOUND: No widget of this name in the list (not built, or its template was refused). */
esp_err_t get_widget_by_name(const char *widget_type_name, widget_t **widget_info)
{
    if (widget_type_name == NULL)
        return ESP_ERR_INVALID_ARG;

    for (uint8_t i = 0; i < size_widget_info_list; i++)
    {
        if (check_widget_type_by_id(widget_type_name, widget_info_list[i].type))
        {
            *widget_info = &widget_info_list[i];
            return ESP_OK;
        }
    }
    return ESP_ERR_NOT_FOUND;
}

/* Updates widget information in the widget list based on widget ID, and stores what the user chose */
/* @Parameters: */
/*     - update: Pointer to a widget_update_t structure containing the updated widget information. */
/*               update->config is consumed (freed) by this function once the widget was found. */
/* @Return: */
/*     - ESP_OK: Widget information successfully updated (a failure to write the instance file is logged). */
/*     - ESP_FAIL: The template of the widget cannot be read; nothing was changed. */
/*     - ESP_ERR_INVALID_ARG: Update structure or ID is NULL. */
/*     - ESP_ERR_NOT_FOUND: Widget ID not found in the list. */
/* Config keys the template does not declare, or marks `internal`, are ignored (neither stored nor refused). */
esp_err_t update_widget_info(const widget_update_t *update)
{
    if (update == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    for (uint8_t i = 0; i < size_widget_info_list; i++)
    {
        if (widget_info_list[i].type == update->type)
        {
            cJSON *tmpl = NULL;
            if (widget_template_read(update->type, &tmpl) != ESP_OK)
            {
                widget_config_list_free(update->config);
                return ESP_FAIL;
            }

            widget_info_list[i].pos_x = update->pos_x;
            widget_info_list[i].pos_y = update->pos_y;
            widget_info_list[i].width = update->width;
            widget_info_list[i].height = update->height;
            widget_info_list[i].flag = update->flag;
            widget_info_list[i].update_data_interval_ms = update->update_data_interval_ms;
            widget_info_list[i].update_schedule_start = update->update_schedule_start;
            widget_info_list[i].update_schedule_end   = update->update_schedule_end;

            bool config_changed = false;
            for (widget_config_t *new_conf = update->config; new_conf; new_conf = new_conf->next)
            {
                if (!widget_template_is_user_setting(tmpl, new_conf->key))
                {
                    ESP_LOGW("widget_list", "%s: ignoring config key '%s' (not a user setting of the template)",
                             get_widget_type_to_string(update->type), new_conf->key);
                    continue;
                }

                widget_config_t *current_conf = widget_config_list_find(widget_info_list[i].config, new_conf->key);
                if (current_conf)
                {
                    if (current_conf->value == NULL || strcmp(current_conf->value, new_conf->value) != 0)
                        config_changed = true;

                    char *copy = strdup(new_conf->value);
                    if (copy)
                    {
                        free(current_conf->value);
                        current_conf->value = copy;
                    }
                }
                else
                {
                    widget_config_t *head = widget_config_list_create_node(widget_info_list[i].config, new_conf->key, new_conf->value);
                    if (head)
                        widget_info_list[i].config = head;
                    config_changed = true;
                }
            }
            widget_config_list_free(update->config);

            /* A new setting (a calendar address, a city, an API key) makes the data the widget shows obsolete.
             * Its data are fetched by the update manager when update_data_timestamp is 0, otherwise only once
             * update_data_interval_ms has elapsed since the last cycle: up to a day for the calendar, so the widget
             * kept its "Loading..." until then (and after the next reset). */
            if (config_changed)
                widget_info_list[i].update_data_timestamp = 0;

            widget_instance_write(&widget_info_list[i], tmpl);
            cJSON_Delete(tmpl);
            return ESP_OK;
        }
    }

    return ESP_ERR_NOT_FOUND;
}

/* Converts widget type to a string representation */
/* @Parameters: */
/*     - type: Type of the widget (widget_type_t) to convert to string. */
/* @Return: */
/*     - const char*: String representing the widget type. */
/* const char *get_widget_type_to_string(widget_type_t type) */
/* { */
/*     switch (type) */
/*     { */
/*         case WIDGET_TYPE_STATUS_BAR: return "status_bar"; */
/*         case WIDGET_TYPE_SENSOR_BME680: return "sensor_BME680"; */
/*         case WIDGET_TYPE_DAY_WEATHER: return "day_weather"; */
/*         default: return "Unknown Widget"; */
/*     } */
/* } */

/* Adds a new widget node to the beginning of the widget node list */
/* @Parameters: */
/*     - first_node: Pointer to the first node in the widget node list. */
/*     - widget: Pointer to the widget_t structure to be added in the new node. */
/* @Return: */
/*     - widget_node_t*: Pointer to the new head of the widget node list. */
/*     - NULL: Memory allocation for the new node failed. */
widget_node_t *create_widget_display_list_node(widget_node_t *head, widget_t *widget)
{
    widget_node_t *new_node = malloc(sizeof(widget_node_t));
    if (new_node == NULL)
        return NULL;

    new_node->widget = widget;
    new_node->next = head;
    return new_node;
}

bool check_widget_exists_in_display_list(const widget_type_t type, const uint8_t screen_id)
{
    screen_t *screen = &get_main_display()->screen[screen_id];
    widget_node_t *current = screen->widget_display_list;
    while (current != NULL)
    {
        if (current->widget->type == type)
            return true;
        current = current->next;
    }
    return false;
}

bool check_widget_exists_in_any_display_list(const widget_type_t type)
{
    display_t *display = get_main_display();
    for (uint8_t i = 0; i < MAX_SCREEN; i++)
    {
        widget_node_t *current = display->screen[i].widget_display_list;
        while (current != NULL)
        {
            if (current->widget->type == type)
                return true;
            current = current->next;
        }
    }
    return false;
}


/* Compares a widget ID string with a specific widget type */
/* @Parameters: */
/*     - id: Pointer to a constant character string representing the widget ID. */
/*     - type: Type of the widget (widget_type_t) to compare against the ID. */
/* @Return: */
/*     - true: The ID matches the specified widget type. */
/*     - false: The ID does not match the specified widget type. */
bool check_widget_type_by_id(const char *id, widget_type_t type)
{
    return strcmp(id, get_widget_type_to_string(type)) == 0;
}
