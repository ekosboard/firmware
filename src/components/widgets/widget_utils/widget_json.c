#include "UI.h"
#include "cJSON.h"
#include "esp_err.h"
#include "esp_log.h"
#include "filesystem_interface.h"
#include "widget.h"
#include "widget_config_list.h"
#include "widget_template_interval.h"
#include "widget_schedule.h"
#include <stdlib.h>
#include <string.h>

static const char *TAG = "widget_instance";

/* Format of the instance file (api/schema/widget-instance.schema.json, schema 1).
 * An instance holds ONLY what the user chose; everything else is read from the template
 * (widget_template_loader.c) every time the board starts. */

/* Reads a JSON number into a uint16_t. Returns false (and leaves *out alone) when the item is
 * not a number or is outside [min, UINT16_MAX]. */
static bool json_to_u16(const cJSON *item, uint16_t *out, int min)
{
    if (!cJSON_IsNumber(item) || item->valuedouble < min || item->valuedouble > UINT16_MAX)
        return false;
    *out = (uint16_t)item->valuedouble;
    return true;
}

/* Overlays the user's values of an instance on a widget that already holds the template
 * defaults. Unknown keys are ignored. A setting that the template does not declare, or that
 * it marks `internal`, is ignored too: the user cannot set it. */
void widget_apply_instance(widget_t *widget, const cJSON *tmpl, const cJSON *inst)
{
    if (!widget || !tmpl || !cJSON_IsObject(inst))
        return;

    const char *name = get_widget_type_to_string(widget->type);

    const cJSON *schema = cJSON_GetObjectItemCaseSensitive(inst, "schema");
    if (!cJSON_IsNumber(schema))
        ESP_LOGW(TAG, "%s: instance without 'schema' (written by an older firmware): reading the keys it knows", name);

    const cJSON *pos = cJSON_GetObjectItemCaseSensitive(inst, "position");
    if (cJSON_IsObject(pos))
    {
        json_to_u16(cJSON_GetObjectItemCaseSensitive(pos, "x"), &widget->pos_x, 0);
        json_to_u16(cJSON_GetObjectItemCaseSensitive(pos, "y"), &widget->pos_y, 0);
    }

    const cJSON *size = cJSON_GetObjectItemCaseSensitive(inst, "size");
    if (cJSON_IsObject(size))
    {
        json_to_u16(cJSON_GetObjectItemCaseSensitive(size, "width"), &widget->width, 1);
        json_to_u16(cJSON_GetObjectItemCaseSensitive(size, "height"), &widget->height, 1);
    }

    const cJSON *interval = cJSON_GetObjectItemCaseSensitive(inst, "update_interval");
    if (cJSON_IsString(interval))
    {
        uint32_t ms = widget_template_parse_interval_ms(interval->valuestring);
        if (ms > 0)
            widget->update_data_interval_ms = ms;
    }

    const cJSON *schedule = cJSON_GetObjectItemCaseSensitive(inst, "update_schedule");
    if (cJSON_IsObject(schedule))
    {
        const cJSON *start = cJSON_GetObjectItemCaseSensitive(schedule, "start");
        const cJSON *end   = cJSON_GetObjectItemCaseSensitive(schedule, "end");
        uint16_t s = 0, e = 0;
        if (cJSON_IsString(start) && cJSON_IsString(end) &&
                widget_schedule_parse_time(start->valuestring, &s) == ESP_OK &&
                widget_schedule_parse_time(end->valuestring, &e) == ESP_OK)
        {
            widget->update_schedule_start = (e == WIDGET_SCHEDULE_DISABLED) ? 0 : s;
            widget->update_schedule_end = e;
        }
    }

    const cJSON *config = cJSON_GetObjectItemCaseSensitive(inst, "config");
    if (cJSON_IsObject(config))
    {
        const cJSON *entry = NULL;
        cJSON_ArrayForEach(entry, config)
        {
            if (!cJSON_IsString(entry) || entry->string == NULL)
                continue;
            if (!widget_template_is_user_setting(tmpl, entry->string))
            {
                ESP_LOGW(TAG, "%s: ignoring stored key '%s' (not a user setting of the template)", name, entry->string);
                continue;
            }
            widget_config_t *node = widget_config_list_find(widget->config, entry->string);
            char *copy = node ? strdup(entry->valuestring) : NULL;
            if (copy)
            {
                free(node->value);
                node->value = copy;
            }
        }
    }
}

/* Builds the path of the instance file of a widget: instance/<widget_type>.json */
static esp_err_t get_instance_path(widget_type_t type, char *out, size_t out_size)
{
    char filename[64];
    snprintf(filename, sizeof(filename), "%s.json", get_widget_type_to_string(type));
    return lfs_get_instance_path(filename, out, out_size);
}

/* Writes the instance file of a widget: only the values the user chose.
 *   - position and size: always (an instance exists because the user placed the widget)
 *   - update_interval, update_schedule: only when they differ from the template
 *   - config: only the non-internal settings declared by the template whose value differs
 *     from the template default
 * Values are never logged: settings can hold API keys. */
esp_err_t widget_instance_write(const widget_t *widget, const cJSON *tmpl)
{
    if (!widget || !tmpl)
        return ESP_ERR_INVALID_ARG;

    const char *name = get_widget_type_to_string(widget->type);

    uint32_t def_interval_ms = 0;
    uint16_t def_start = 0, def_end = WIDGET_SCHEDULE_DISABLED;
    widget_template_defaults(tmpl, &def_interval_ms, &def_start, &def_end);

    cJSON *root = cJSON_CreateObject();
    if (!root)
        return ESP_ERR_NO_MEM;

    cJSON_AddNumberToObject(root, "schema", 1);
    cJSON_AddStringToObject(root, "widget_type", name);

    cJSON *pos = cJSON_AddObjectToObject(root, "position");
    if (pos)
    {
        cJSON_AddNumberToObject(pos, "x", widget->pos_x);
        cJSON_AddNumberToObject(pos, "y", widget->pos_y);
    }

    cJSON *size = cJSON_AddObjectToObject(root, "size");
    if (size)
    {
        cJSON_AddNumberToObject(size, "width", widget->width);
        cJSON_AddNumberToObject(size, "height", widget->height);
    }

    if (widget->update_data_interval_ms != def_interval_ms)
    {
        char interval_str[32];
        widget_template_format_interval_ms(widget->update_data_interval_ms, interval_str, sizeof(interval_str));
        cJSON_AddStringToObject(root, "update_interval", interval_str);
    }

    bool disabled_now = (widget->update_schedule_end == WIDGET_SCHEDULE_DISABLED);
    bool disabled_def = (def_end == WIDGET_SCHEDULE_DISABLED);
    if (disabled_now != disabled_def ||
            (!disabled_now && (widget->update_schedule_start != def_start || widget->update_schedule_end != def_end)))
    {
        cJSON *schedule = cJSON_AddObjectToObject(root, "update_schedule");
        if (schedule)
        {
            char time_buf[6];
            widget_schedule_format_time(disabled_now ? 0 : widget->update_schedule_start, time_buf, sizeof(time_buf));
            cJSON_AddStringToObject(schedule, "start", time_buf);
            widget_schedule_format_time(disabled_now ? 0 : widget->update_schedule_end, time_buf, sizeof(time_buf));
            cJSON_AddStringToObject(schedule, "end", time_buf);
        }
    }

    cJSON *config = NULL;
    const cJSON *settings = cJSON_GetObjectItemCaseSensitive(tmpl, "settings");
    const cJSON *setting = NULL;
    cJSON_ArrayForEach(setting, settings)
    {
        const cJSON *key = cJSON_GetObjectItemCaseSensitive(setting, "key");
        const cJSON *def = cJSON_GetObjectItemCaseSensitive(setting, "default");
        if (!cJSON_IsString(key) || !cJSON_IsString(def) ||
                !widget_template_is_user_setting(tmpl, key->valuestring))
            continue;

        const widget_config_t *node = widget_config_list_find(widget->config, key->valuestring);
        if (node && node->value && strcmp(node->value, def->valuestring) != 0)
        {
            if (!config)
                config = cJSON_AddObjectToObject(root, "config");
            if (config)
                cJSON_AddStringToObject(config, key->valuestring, node->value);
        }
    }

    char *out = cJSON_Print(root);
    cJSON_Delete(root);
    if (!out)
        return ESP_ERR_NO_MEM;

    char instance_path[MAX_PATH_LEN];
    esp_err_t err = get_instance_path(widget->type, instance_path, sizeof(instance_path));
    if (err == ESP_OK)
        err = write_file_lfs(instance_path, out);
    if (err != ESP_OK)
        ESP_LOGE(TAG, "%s: failed to write the instance file", name);

    free(out);
    return err;
}
