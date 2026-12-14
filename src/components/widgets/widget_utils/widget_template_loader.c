#include "cJSON.h"
#include "esp_err.h"
#include "esp_log.h"
#include "filesystem_interface.h"
#include "widget.h"
#include "widget_config_list.h"
#include "widget_schedule.h"
#include "widget_template_interval.h"
#include <string.h>

static const char *TAG = "widget_template";

/* Version of the template format this firmware reads (api/schema/widget-template.schema.json). */
#define WIDGET_TEMPLATE_SCHEMA 1

/* Reads a JSON number that must be an integer within [min, UINT16_MAX]. */
static bool json_is_u16(const cJSON *item, int min)
{
    return cJSON_IsNumber(item) && item->valuedouble >= min && item->valuedouble <= UINT16_MAX;
}

/**
 * @brief Validates the template of a widget (schema 1).
 *
 * Checks the keys the firmware relies on: schema, widget_type, size, position, update_interval
 * and the settings list. Every other key (label, description, iconType, size.min/max,
 * requires.<anything else>...) is ignored, so a newer template with extra keys still loads.
 *
 * @param[in] root          Parsed template.
 * @param[in] expected_name widget_type the widget must have (file name without ".json").
 *
 * @return ESP_OK if the template can be used, ESP_FAIL otherwise (the reason is logged).
 */
static esp_err_t validate_template_json(const cJSON *root, const char *expected_name)
{
    if (!cJSON_IsObject(root))
    {
        ESP_LOGE(TAG, "%s: root is not an object", expected_name);
        return ESP_FAIL;
    }

    const cJSON *schema = cJSON_GetObjectItemCaseSensitive(root, "schema");
    if (!cJSON_IsNumber(schema))
    {
        ESP_LOGE(TAG, "%s: no 'schema' key, this is an old template (schema 0). The template embedded in this firmware is out of date: rebuild and flash the application",
                 expected_name);
        return ESP_FAIL;
    }
    if (schema->valueint != WIDGET_TEMPLATE_SCHEMA)
    {
        ESP_LOGE(TAG, "%s: template schema %d, this firmware reads schema %d", expected_name,
                 schema->valueint, WIDGET_TEMPLATE_SCHEMA);
        return ESP_FAIL;
    }

    const cJSON *wtype = cJSON_GetObjectItemCaseSensitive(root, "widget_type");
    if (!cJSON_IsString(wtype) || strcmp(wtype->valuestring, expected_name) != 0)
    {
        ESP_LOGE(TAG, "%s: missing 'widget_type' or it differs from the file name", expected_name);
        return ESP_FAIL;
    }

    const cJSON *size = cJSON_GetObjectItemCaseSensitive(root, "size");
    if (!cJSON_IsObject(size) ||
            !json_is_u16(cJSON_GetObjectItemCaseSensitive(size, "width"), 1) ||
            !json_is_u16(cJSON_GetObjectItemCaseSensitive(size, "height"), 1))
    {
        ESP_LOGE(TAG, "%s: missing or invalid 'size' (width and height, 1 to 65535)", expected_name);
        return ESP_FAIL;
    }

    const cJSON *pos = cJSON_GetObjectItemCaseSensitive(root, "position");
    if (!cJSON_IsObject(pos) ||
            !json_is_u16(cJSON_GetObjectItemCaseSensitive(pos, "x"), 0) ||
            !json_is_u16(cJSON_GetObjectItemCaseSensitive(pos, "y"), 0))
    {
        ESP_LOGE(TAG, "%s: missing or invalid 'position' (x and y, 0 to 65535)", expected_name);
        return ESP_FAIL;
    }

    const cJSON *interval = cJSON_GetObjectItemCaseSensitive(root, "update_interval");
    if (!cJSON_IsString(interval) || widget_template_parse_interval_ms(interval->valuestring) == 0)
    {
        ESP_LOGE(TAG, "%s: missing or invalid 'update_interval' (like 1d, 6h, 1h30m)", expected_name);
        return ESP_FAIL;
    }

    const cJSON *settings = cJSON_GetObjectItemCaseSensitive(root, "settings");
    if (settings != NULL)
    {
        if (!cJSON_IsArray(settings))
        {
            ESP_LOGE(TAG, "%s: 'settings' is not an array", expected_name);
            return ESP_FAIL;
        }
        int index = 0;
        const cJSON *setting = NULL;
        cJSON_ArrayForEach(setting, settings)
        {
            const cJSON *key = cJSON_GetObjectItemCaseSensitive(setting, "key");
            const cJSON *def = cJSON_GetObjectItemCaseSensitive(setting, "default");
            if (!cJSON_IsString(key) || key->valuestring[0] == '\0' || !cJSON_IsString(def))
            {
                ESP_LOGE(TAG, "%s: settings[%d] needs a string 'key' and a string 'default'", expected_name, index);
                return ESP_FAIL;
            }
            index++;
        }
    }

    return ESP_OK;
}

/* Reads and validates template/<json_path>. The caller deletes *tmpl. */
static esp_err_t read_template_file(const char *json_path, const char *expected_name, cJSON **tmpl)
{
    char template_path[MAX_PATH_LEN];
    if (lfs_get_template_path(json_path, template_path, sizeof(template_path)) != ESP_OK)
    {
        ESP_LOGE(TAG, "%s: template path too long", json_path);
        return ESP_FAIL;
    }

    cJSON *root = read_json_file(template_path);
    if (!root)
    {
        ESP_LOGE(TAG, "%s: template missing or not valid JSON (the start-up sync writes it from the application image: see the widget_templates_sync lines above)", json_path);
        return ESP_FAIL;
    }

    if (validate_template_json(root, expected_name) != ESP_OK)
    {
        cJSON_Delete(root);
        return ESP_FAIL;
    }

    *tmpl = root;
    return ESP_OK;
}

esp_err_t widget_template_read(widget_type_t type, cJSON **tmpl)
{
    if (!tmpl)
        return ESP_ERR_INVALID_ARG;

    const char *name = get_widget_type_to_string(type);
    char filename[64];
    snprintf(filename, sizeof(filename), "%s.json", name);
    return read_template_file(filename, name, tmpl);
}

bool widget_template_is_user_setting(const cJSON *tmpl, const char *key)
{
    if (!tmpl || !key)
        return false;

    const cJSON *settings = cJSON_GetObjectItemCaseSensitive(tmpl, "settings");
    const cJSON *setting = NULL;
    cJSON_ArrayForEach(setting, settings)
    {
        const cJSON *k = cJSON_GetObjectItemCaseSensitive(setting, "key");
        if (cJSON_IsString(k) && strcmp(k->valuestring, key) == 0)
            return !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(setting, "internal"));
    }
    return false;
}

void widget_template_defaults(const cJSON *tmpl, uint32_t *interval_ms, uint16_t *schedule_start, uint16_t *schedule_end)
{
    uint32_t interval = 0;
    uint16_t start = 0, end = WIDGET_SCHEDULE_DISABLED;

    const cJSON *interval_json = cJSON_GetObjectItemCaseSensitive(tmpl, "update_interval");
    if (cJSON_IsString(interval_json))
        interval = widget_template_parse_interval_ms(interval_json->valuestring);

    // No window, an invalid window or 00:00 to 00:00 all mean "no window".
    const cJSON *schedule = cJSON_GetObjectItemCaseSensitive(tmpl, "update_schedule");
    if (cJSON_IsObject(schedule))
    {
        const cJSON *s = cJSON_GetObjectItemCaseSensitive(schedule, "start");
        const cJSON *e = cJSON_GetObjectItemCaseSensitive(schedule, "end");
        uint16_t ps = 0, pe = 0;
        if (cJSON_IsString(s) && cJSON_IsString(e) &&
                widget_schedule_parse_time(s->valuestring, &ps) == ESP_OK &&
                widget_schedule_parse_time(e->valuestring, &pe) == ESP_OK &&
                pe != WIDGET_SCHEDULE_DISABLED)
        {
            start = ps;
            end = pe;
        }
    }

    if (interval_ms)
        *interval_ms = interval;
    if (schedule_start)
        *schedule_start = start;
    if (schedule_end)
        *schedule_end = end;
}

/* Gives the widget what the template says: size, position, refresh, Wi-Fi need and one
 * key/value pair per setting (the pairs the C code of the widget reads), all starting from
 * the template default. */
void widget_apply_template(widget_t *widget, const cJSON *tmpl)
{
    const cJSON *size = cJSON_GetObjectItemCaseSensitive(tmpl, "size");
    widget->width  = (uint16_t)cJSON_GetObjectItemCaseSensitive(size, "width")->valuedouble;
    widget->height = (uint16_t)cJSON_GetObjectItemCaseSensitive(size, "height")->valuedouble;

    const cJSON *pos = cJSON_GetObjectItemCaseSensitive(tmpl, "position");
    widget->pos_x = (uint16_t)cJSON_GetObjectItemCaseSensitive(pos, "x")->valuedouble;
    widget->pos_y = (uint16_t)cJSON_GetObjectItemCaseSensitive(pos, "y")->valuedouble;

    widget_template_defaults(tmpl, &widget->update_data_interval_ms,
                             &widget->update_schedule_start, &widget->update_schedule_end);

    // requires.wifi replaces the old numeric `flag`: the bit is computed here
    const cJSON *needs = cJSON_GetObjectItemCaseSensitive(tmpl, "requires");
    bool wifi = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(needs, "wifi"));
    widget->flag = wifi ? WIFI_REQUIRED : 0;

    // one pair per setting, in the order of the template (the list is built head first)
    widget_config_list_free(widget->config);
    widget->config = NULL;
    const cJSON *settings = cJSON_GetObjectItemCaseSensitive(tmpl, "settings");
    for (int i = cJSON_GetArraySize(settings) - 1; i >= 0; i--)
    {
        const cJSON *setting = cJSON_GetArrayItem(settings, i);
        const cJSON *key = cJSON_GetObjectItemCaseSensitive(setting, "key");
        const cJSON *def = cJSON_GetObjectItemCaseSensitive(setting, "default");
        widget_config_t *head = widget_config_list_create_node(widget->config, key->valuestring, def->valuestring);
        if (head)
            widget->config = head;
    }
}

esp_err_t init_widget_from_template(widget_t *widget, const char *json_path)
{
    if (!widget || !json_path)
        return ESP_FAIL;

    const char *name = get_widget_type_to_string(widget->type);

    cJSON *tmpl = NULL;
    if (read_template_file(json_path, name, &tmpl) != ESP_OK)
    {
        ESP_LOGE(TAG, "%s: widget NOT loaded (template refused)", name);
        return ESP_FAIL;
    }

    widget_apply_template(widget, tmpl);

    // The instance only holds what the user chose. There is none until the widget is placed
    // or configured; the defaults above are then the whole state of the widget.
    char instance_path[MAX_PATH_LEN];
    bool has_instance = false;
    if (lfs_get_instance_path(json_path, instance_path, sizeof(instance_path)) == ESP_OK &&
            check_file_lfs(instance_path) == ESP_OK)
    {
        cJSON *inst = read_json_file(instance_path);
        if (inst)
        {
            widget_apply_instance(widget, tmpl, inst);
            has_instance = true;
        }
        else
        {
            ESP_LOGW(TAG, "%s: instance file is not valid JSON, using the template defaults", name);
        }
        cJSON_Delete(inst);
    }

    ESP_LOGI(TAG, "%s: loaded (%d settings, wifi %s, %s)", name,
             cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(tmpl, "settings")),
             (widget->flag & WIFI_REQUIRED) ? "required" : "not needed",
             has_instance ? "user values applied from the instance" : "no instance yet, template defaults");

    cJSON_Delete(tmpl);
    return ESP_OK;
}
