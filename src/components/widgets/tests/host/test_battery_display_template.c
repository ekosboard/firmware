/* Host test of the template of battery_display and of what becomes of the instances that boards already hold. The real loaders
 * (widget_template_loader.c, widget_json.c, widget_schedule.c: the template is validated and applied, an instance is overlaid, an
 * instance is written) run on the real template file src/littlefs/template/battery_display.json, with the file system replaced by a
 * few strings. Usage: test_battery_display_template <template-dir>. Exit status 0 = every check passed.
 *
 * What it settles (the questions of the rework of 2026-12-20):
 *   - an instance that has no `show_voltage` shows the voltage, as it always did;
 *   - an instance written before the rework, with the old default window, takes the NEW window of the template (06:00 to 22:00) and the
 *     new interval, because an instance only stores what differs from the template; one that holds an explicit window keeps it;
 *   - what a PUT does to that, and what is written back. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "widget.h"
#include "filesystem_interface.h"
#include "widget_template_interval.h"
#include "widget_schedule.h"
#include "battery_display_model.h"

static int g_checks, g_failed;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_STR(a, b) do { const char *x_ = (a), *y_ = (b); g_checks++; if (x_ == NULL || strcmp(x_, y_) != 0) { g_failed++; \
    printf("FAIL %s:%d: %s is \"%s\", wanted \"%s\"\n", __FILE__, __LINE__, #a, x_ ? x_ : "(null)", y_); } } while (0)
#define CHECK_INT(a, b) do { long x_ = (long)(a), y_ = (long)(b); g_checks++; if (x_ != y_) { g_failed++; \
    printf("FAIL %s:%d: %s is %ld, wanted %ld\n", __FILE__, __LINE__, #a, x_, y_); } } while (0)

/* ------------------------------------------------------------------ the platform */

static char g_log[1 << 14];
static size_t g_log_used;
void harness_log(const char *level, const char *tag, const char *fmt, ...)
{
    va_list ap;
    if (g_log_used + 300 >= sizeof(g_log))
        return;
    g_log_used += (size_t)snprintf(g_log + g_log_used, 60, "%s (%s) ", level, tag);
    va_start(ap, fmt);
    g_log_used += (size_t)vsnprintf(g_log + g_log_used, 230, fmt, ap);
    va_end(ap);
    g_log[g_log_used++] = '\n';
    g_log[g_log_used] = '\0';
}
static void log_reset(void) { g_log_used = 0; g_log[0] = '\0'; }

static const char *g_template_dir;
static const char *g_instance;              /* the text of the instance file, NULL: there is none */
static char g_written[2048];
static int g_writes;

const char *get_widget_type_to_string(widget_type_t type)
{
    return type == WIDGET_TYPE_BATTERY_DISPLAY ? "battery_display" : "unknown";
}

esp_err_t lfs_get_template_path(const char *filename, char *out, size_t size)
{
    return snprintf(out, size, "%s/%s", g_template_dir, filename) < (int)size ? ESP_OK : ESP_FAIL;
}

esp_err_t lfs_get_instance_path(const char *filename, char *out, size_t size)
{
    return snprintf(out, size, "instance/%s", filename) < (int)size ? ESP_OK : ESP_FAIL;
}

esp_err_t check_file_lfs(const char *path)
{
    return strncmp(path, "instance/", 9) == 0 && g_instance == NULL ? ESP_FAIL : ESP_OK;
}

cJSON *read_json_file(const char *path)
{
    if (strncmp(path, "instance/", 9) == 0)
        return g_instance ? cJSON_Parse(g_instance) : NULL;

    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    char buf[8192];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';
    return cJSON_Parse(buf);
}

esp_err_t write_file_lfs(const char *path, char *data)
{
    (void)path;
    snprintf(g_written, sizeof(g_written), "%s", data);
    g_writes++;
    return ESP_OK;
}

/* ------------------------------------------------------------------ helpers */

static const char *config_of(const widget_t *w, const char *key)
{
    return widget_config_list_get_value(w->config, key);
}

/* A board that boots: the template, then the instance it holds (or none). */
static void boot(widget_t *w, const char *instance)
{
    widget_config_list_free(w->config);                 /* the settings of the previous boot */
    memset(w, 0, sizeof(*w));
    w->type = WIDGET_TYPE_BATTERY_DISPLAY;
    g_instance = instance;
    log_reset();
    CHECK(init_widget_from_template(w, "battery_display.json") == ESP_OK);
}

static void window(const widget_t *w, int *start, int *end)
{
    *start = w->update_schedule_start;
    *end = w->update_schedule_end;
}

/* What is written for a widget, as a parsed object */
static cJSON *write_instance(const widget_t *w)
{
    cJSON *tmpl = NULL;

    CHECK(widget_template_read(w->type, &tmpl) == ESP_OK);
    g_written[0] = '\0';
    CHECK(widget_instance_write(w, tmpl) == ESP_OK);
    cJSON_Delete(tmpl);
    return cJSON_Parse(g_written);
}

/* ------------------------------------------------------------------ the tests */

static void test_template(void)
{
    widget_t w = { 0 };

    boot(&w, NULL);
    CHECK_INT(w.width, 150);
    CHECK_INT(w.height, 100);
    CHECK_INT(w.pos_x, 8);
    CHECK_INT(w.pos_y, 8);
    CHECK_INT(w.update_data_interval_ms, 3600u * 1000u);
    CHECK_INT(w.update_schedule_start, 6 * 60);
    CHECK_INT(w.update_schedule_end, 22 * 60);
    CHECK((w.flag & WIFI_REQUIRED) == 0);               /* no network */
    CHECK_STR(config_of(&w, "show_voltage"), "true");   /* the default of the setting, in a string like every setting */
    CHECK_STR(config_of(&w, "data_source"), "battery");
    CHECK_STR(config_of(&w, "data_key"), "battery_pct");
    CHECK(battery_display_show_voltage(config_of(&w, "show_voltage")));
    CHECK_INT(battery_display_class(w.width, w.height), BATTERY_DISPLAY_S);     /* the default size is the class S */

    /* the template declares size.min, which the loader ignores (it belongs to the Layout Editor of the app) */
    cJSON *tmpl = NULL;
    CHECK(widget_template_read(WIDGET_TYPE_BATTERY_DISPLAY, &tmpl) == ESP_OK);
    const cJSON *size = cJSON_GetObjectItemCaseSensitive(tmpl, "size");
    const cJSON *min = cJSON_GetObjectItemCaseSensitive(size, "min");
    CHECK(cJSON_IsObject(min));
    CHECK_INT(cJSON_GetObjectItemCaseSensitive(min, "width")->valueint, 114);
    CHECK_INT(cJSON_GetObjectItemCaseSensitive(min, "height")->valueint, 44);
    CHECK_INT(battery_display_class(114, 44), BATTERY_DISPLAY_MINI);            /* size.min is the MINI class */
    CHECK(widget_template_is_user_setting(tmpl, "show_voltage"));
    CHECK(!widget_template_is_user_setting(tmpl, "data_source"));
    CHECK(!widget_template_is_user_setting(tmpl, "data_key"));
    CHECK(!widget_template_is_user_setting(tmpl, "nothing"));

    /* the setting: boolean, labelled, defaulting to the string "true" */
    const cJSON *settings = cJSON_GetObjectItemCaseSensitive(tmpl, "settings");
    const cJSON *first = cJSON_GetArrayItem(settings, 0);
    CHECK_STR(cJSON_GetObjectItemCaseSensitive(first, "key")->valuestring, "show_voltage");
    CHECK_STR(cJSON_GetObjectItemCaseSensitive(first, "type")->valuestring, "boolean");
    CHECK_STR(cJSON_GetObjectItemCaseSensitive(first, "default")->valuestring, "true");
    CHECK_STR(cJSON_GetObjectItemCaseSensitive(first, "label")->valuestring, "Show voltage");
    CHECK_INT(cJSON_GetArraySize(settings), 3);
    cJSON_Delete(tmpl);

    /* the window is a plain 06:00 to 22:00 window (no wrap), and the interval one hour: a reading per hour in the day */
    CHECK(w.update_schedule_start < w.update_schedule_end);
    CHECK_INT(widget_template_parse_interval_ms("1h"), w.update_data_interval_ms);
    widget_config_list_free(w.config);
}

/* An instance stores what the user chose and nothing else (api/schema/widget-instance.schema.json). */
static void test_old_instances(void)
{
    widget_t w = { 0 };
    int s, e;

    /* 1. an instance written by the firmware BEFORE the rework for a widget the user had placed and left alone: position and size only. It
     *    is the case of every board in the field: the window was the old default, which an instance does not store. */
    boot(&w, "{\"schema\":1,\"widget_type\":\"battery_display\",\"position\":{\"x\":40,\"y\":300},\"size\":{\"width\":150,\"height\":100}}");
    CHECK_INT(w.pos_x, 40);
    CHECK_INT(w.pos_y, 300);
    CHECK_INT(w.width, 150);
    CHECK_INT(w.height, 100);
    window(&w, &s, &e);
    CHECK_INT(s, 6 * 60);                               /* the NEW window of the template */
    CHECK_INT(e, 22 * 60);
    CHECK_INT(w.update_data_interval_ms, 3600u * 1000u);
    CHECK_STR(config_of(&w, "show_voltage"), "true");   /* no setting stored: the voltage stays */
    CHECK(battery_display_show_voltage(config_of(&w, "show_voltage")));

    /* 2. the same instance in the oldest shape the loader still reads (no `schema`): same result */
    boot(&w, "{\"widget_type\":\"battery_display\",\"position\":{\"x\":0,\"y\":0},\"size\":{\"width\":150,\"height\":100}}");
    window(&w, &s, &e);
    CHECK_INT(s, 6 * 60);
    CHECK_INT(e, 22 * 60);
    CHECK_STR(config_of(&w, "show_voltage"), "true");

    /* 3. an instance that holds a window of its own keeps it: it is not forged. A client that sent the old window in a PUT, or a user who
     *    chose 00:00 to 01:00, is in this case. */
    boot(&w, "{\"schema\":1,\"widget_type\":\"battery_display\",\"position\":{\"x\":8,\"y\":8},\"size\":{\"width\":150,\"height\":100},"
             "\"update_schedule\":{\"start\":\"00:00\",\"end\":\"01:00\"}}");
    window(&w, &s, &e);
    CHECK_INT(s, 0);
    CHECK_INT(e, 60);
    CHECK_INT(w.update_data_interval_ms, 3600u * 1000u);        /* the interval is the template's: it was not stored */

    /* 4. an instance with its own interval */
    boot(&w, "{\"schema\":1,\"widget_type\":\"battery_display\",\"position\":{\"x\":8,\"y\":8},\"size\":{\"width\":150,\"height\":100},\"update_interval\":\"30m\"}");
    CHECK_INT(w.update_data_interval_ms, 30u * 60u * 1000u);
    window(&w, &s, &e);
    CHECK_INT(e, 22 * 60);

    /* 5. the setting stored by the new firmware, and a firmware that does not know the key: ignored with no harm */
    boot(&w, "{\"schema\":1,\"widget_type\":\"battery_display\",\"position\":{\"x\":8,\"y\":8},\"size\":{\"width\":250,\"height\":140},"
             "\"config\":{\"show_voltage\":\"false\"}}");
    CHECK_STR(config_of(&w, "show_voltage"), "false");
    CHECK(!battery_display_show_voltage(config_of(&w, "show_voltage")));
    CHECK_INT(battery_display_class(w.width, w.height), BATTERY_DISPLAY_M);

    /* 6. keys the template does not declare, and the internal ones, are ignored; the user's key still applies */
    boot(&w, "{\"schema\":1,\"widget_type\":\"battery_display\",\"position\":{\"x\":8,\"y\":8},\"size\":{\"width\":150,\"height\":100},"
             "\"config\":{\"data_source\":\"bme680\",\"nothing\":\"x\",\"show_voltage\":\"false\"}}");
    CHECK_STR(config_of(&w, "data_source"), "battery");
    CHECK(config_of(&w, "nothing") == NULL);
    CHECK_STR(config_of(&w, "show_voltage"), "false");

    /* 7. a size under the minimum of the template is kept as stored (the firmware has no minimum): it draws as MINI */
    boot(&w, "{\"schema\":1,\"widget_type\":\"battery_display\",\"position\":{\"x\":8,\"y\":8},\"size\":{\"width\":100,\"height\":40}}");
    CHECK_INT(w.width, 100);
    CHECK_INT(battery_display_class(w.width, w.height), BATTERY_DISPLAY_MINI);

    /* 8. an instance that is not JSON: the template defaults, with a warning */
    boot(&w, "{not json");
    CHECK_INT(w.width, 150);
    CHECK_STR(config_of(&w, "show_voltage"), "true");
    window(&w, &s, &e);
    CHECK_INT(e, 22 * 60);
    widget_config_list_free(w.config);
}

static void test_writing(void)
{
    widget_t w = { 0 };
    cJSON *j;

    /* A widget at the defaults of the new template, placed by a PUT: position and size only. Neither the window nor the setting. */
    boot(&w, NULL);
    w.pos_x = 20;
    w.pos_y = 30;
    j = write_instance(&w);
    CHECK(j != NULL);
    CHECK_INT(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(j, "position"), "x")->valueint, 20);
    CHECK(cJSON_GetObjectItemCaseSensitive(j, "update_schedule") == NULL);
    CHECK(cJSON_GetObjectItemCaseSensitive(j, "update_interval") == NULL);
    CHECK(cJSON_GetObjectItemCaseSensitive(j, "config") == NULL);
    cJSON_Delete(j);

    /* The user turns the voltage off: only that key is stored, as a string */
    {
        widget_config_t *n = widget_config_list_find(w.config, "show_voltage");
        free(n->value);
        n->value = strdup("false");
    }
    j = write_instance(&w);
    const cJSON *config = cJSON_GetObjectItemCaseSensitive(j, "config");
    CHECK(cJSON_IsObject(config));
    CHECK_INT(cJSON_GetArraySize(config), 1);
    CHECK_STR(cJSON_GetObjectItemCaseSensitive(config, "show_voltage")->valuestring, "false");
    CHECK(cJSON_GetObjectItemCaseSensitive(j, "update_schedule") == NULL);
    cJSON_Delete(j);

    /* ...and back to the default: nothing is stored for it any more */
    {
        widget_config_t *n = widget_config_list_find(w.config, "show_voltage");
        free(n->value);
        n->value = strdup("true");
    }
    j = write_instance(&w);
    CHECK(cJSON_GetObjectItemCaseSensitive(j, "config") == NULL);
    cJSON_Delete(j);

    /* An instance that held the old window (a client that sent it): written back as it is, so it stays: what is stored is what differs from the
     * template, and 00:00 to 01:00 now differs from it. */
    boot(&w, "{\"schema\":1,\"widget_type\":\"battery_display\",\"position\":{\"x\":8,\"y\":8},\"size\":{\"width\":150,\"height\":100},"
             "\"update_schedule\":{\"start\":\"00:00\",\"end\":\"01:00\"}}");
    j = write_instance(&w);
    const cJSON *sched = cJSON_GetObjectItemCaseSensitive(j, "update_schedule");
    CHECK(cJSON_IsObject(sched));
    CHECK_STR(cJSON_GetObjectItemCaseSensitive(sched, "start")->valuestring, "00:00");
    CHECK_STR(cJSON_GetObjectItemCaseSensitive(sched, "end")->valuestring, "01:00");
    cJSON_Delete(j);

    /* A widget that took the new window from the template, written back: no window stored, it will follow the template if it changes again */
    boot(&w, "{\"schema\":1,\"widget_type\":\"battery_display\",\"position\":{\"x\":8,\"y\":8},\"size\":{\"width\":150,\"height\":100}}");
    j = write_instance(&w);
    CHECK(cJSON_GetObjectItemCaseSensitive(j, "update_schedule") == NULL);
    cJSON_Delete(j);

    /* What a PUT does: widgets.c starts from the window the widget holds NOW (the template's, for the instance above), and replaces it only when
     * the body carries `update_schedule`. So a PUT without one keeps the new window, and one that carries the old window stores it. (The
     * handler is not compiled here: this is what update_widget_info() + widget_instance_write() do with the two inputs.) */
    boot(&w, "{\"schema\":1,\"widget_type\":\"battery_display\",\"position\":{\"x\":8,\"y\":8},\"size\":{\"width\":150,\"height\":100}}");
    w.update_schedule_start = 0;
    w.update_schedule_end = 60;
    j = write_instance(&w);
    CHECK(cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(j, "update_schedule")));
    cJSON_Delete(j);
    widget_config_list_free(w.config);
}

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        fprintf(stderr, "usage: test_battery_display_template <template-dir>\n");
        return 2;
    }
    g_template_dir = argv[1];

    test_template();
    test_old_instances();
    test_writing();

    printf("battery_display template and instances: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
