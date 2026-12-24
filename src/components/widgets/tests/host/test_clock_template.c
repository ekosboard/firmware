/* Host test of the template of clock and of what becomes of the instances that boards already hold. The real loaders
 * (widget_template_loader.c, widget_json.c: the template is validated and applied, an instance is overlaid, an instance is written)
 * run on the real template file src/littlefs/template/clock.json, with the file system replaced by a few strings.
 * Usage: test_clock_template <template-dir>. Exit status 0 = every check passed.
 *
 * What it settles (the setting "show_date" of 2026-12-22):
 *   - a widget with no instance, and an instance written before the setting existed, show the date;
 *   - "false" is kept and written back, "true" (the default) is not written;
 *   - nothing else of the template moved: size, minimum, interval, window, no network, the other two settings. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "widget.h"
#include "filesystem_interface.h"
#include "widget_template_interval.h"
#include "widget_schedule.h"
#include "clock_model.h"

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

const char *get_widget_type_to_string(widget_type_t type)
{
    return type == WIDGET_TYPE_CLOCK ? "clock" : "unknown";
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
    return ESP_OK;
}

/* ------------------------------------------------------------------ helpers */

static const char *config_of(const widget_t *w, const char *key)
{
    return widget_config_list_get_value(w->config, key);
}

/* What widget/clock.c does with the setting of the widget. */
static bool date_shown(const widget_t *w)
{
    return clock_model_parse_show_date(config_of(w, CLOCK_SHOW_DATE_KEY));
}

/* A board that boots: the template, then the instance it holds (or none). */
static void boot(widget_t *w, const char *instance)
{
    widget_config_list_free(w->config);
    memset(w, 0, sizeof(*w));
    w->type = WIDGET_TYPE_CLOCK;
    g_instance = instance;
    log_reset();
    CHECK(init_widget_from_template(w, "clock.json") == ESP_OK);
}

static cJSON *write_instance(const widget_t *w)
{
    cJSON *tmpl = NULL;

    CHECK(widget_template_read(w->type, &tmpl) == ESP_OK);
    g_written[0] = '\0';
    CHECK(widget_instance_write(w, tmpl) == ESP_OK);
    cJSON_Delete(tmpl);
    return cJSON_Parse(g_written);
}

/* The config node a PUT changes (widgets.c puts the strings of the request in it). */
static void put_value(widget_t *w, const char *key, const char *value)
{
    widget_config_t *node = widget_config_list_find(w->config, key);
    CHECK(node != NULL);
    if (node == NULL)
        return;
    free(node->value);
    node->value = strdup(value);
}

static const char *written_config(const cJSON *j, const char *key)
{
    const cJSON *config = cJSON_GetObjectItemCaseSensitive(j, "config");
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(config, key);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}

/* ------------------------------------------------------------------ the tests */

static void test_template(void)
{
    widget_t w = { 0 };

    boot(&w, NULL);
    CHECK_INT(w.width, 280);
    CHECK_INT(w.height, 160);
    CHECK_INT(clock_model_class(w.width, w.height), CLOCK_CLASS_M);
    CHECK_INT(w.pos_x, 8);
    CHECK_INT(w.pos_y, 8);
    CHECK_INT(w.update_data_interval_ms, 5u * 60u * 1000u);
    CHECK((w.flag & WIFI_REQUIRED) == 0);
    CHECK_STR(config_of(&w, "style"), "paper");
    CHECK_STR(config_of(&w, "show_date"), "true");
    CHECK_STR(config_of(&w, "align_to_clock"), "true");
    CHECK(date_shown(&w));

    cJSON *tmpl = NULL;
    CHECK(widget_template_read(WIDGET_TYPE_CLOCK, &tmpl) == ESP_OK);
    CHECK(widget_template_is_user_setting(tmpl, "show_date"));
    CHECK(widget_template_is_user_setting(tmpl, "style"));
    CHECK(!widget_template_is_user_setting(tmpl, "align_to_clock"));
    const cJSON *settings = cJSON_GetObjectItemCaseSensitive(tmpl, "settings"), *s = NULL;
    int n = 0, found = 0;
    cJSON_ArrayForEach(s, settings)
    {
        n++;
        if (strcmp(cJSON_GetObjectItemCaseSensitive(s, "key")->valuestring, "show_date") != 0)
            continue;
        found++;
        CHECK_STR(cJSON_GetObjectItemCaseSensitive(s, "type")->valuestring, "boolean");
        CHECK_STR(cJSON_GetObjectItemCaseSensitive(s, "default")->valuestring, "true");
        CHECK_STR(cJSON_GetObjectItemCaseSensitive(s, "label")->valuestring, "Show date");
        CHECK(cJSON_IsString(cJSON_GetObjectItemCaseSensitive(s, "help")));
    }
    CHECK_INT(n, 3);
    CHECK_INT(found, 1);
    const cJSON *min = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(tmpl, "size"), "min");
    CHECK_INT(cJSON_GetObjectItemCaseSensitive(min, "width")->valueint, 200);
    CHECK_INT(cJSON_GetObjectItemCaseSensitive(min, "height")->valueint, 120);
    cJSON_Delete(tmpl);
    widget_config_list_free(w.config);
}

/* An instance stores what differs from the template: those written before the setting say nothing of it. */
static void test_old_instances(void)
{
    widget_t w = { 0 };

    boot(&w, "{\"schema\":1,\"widget_type\":\"clock\",\"position\":{\"x\":40,\"y\":300},\"size\":{\"width\":200,\"height\":120}}");
    CHECK_INT(w.pos_x, 40);
    CHECK_STR(config_of(&w, "show_date"), "true");
    CHECK(date_shown(&w));

    boot(&w, "{\"schema\":1,\"widget_type\":\"clock\",\"position\":{\"x\":8,\"y\":8},\"size\":{\"width\":360,\"height\":240},"
             "\"update_interval\":\"1m\",\"config\":{\"style\":\"block\"}}");
    CHECK_STR(config_of(&w, "style"), "block");
    CHECK_STR(config_of(&w, "show_date"), "true");
    CHECK(date_shown(&w));
    CHECK_INT(w.update_data_interval_ms, 60u * 1000u);

    /* the oldest shape the loader still reads (no `schema`) */
    boot(&w, "{\"widget_type\":\"clock\",\"position\":{\"x\":0,\"y\":0},\"size\":{\"width\":280,\"height\":160}}");
    CHECK(date_shown(&w));

    boot(&w, "{not json");
    CHECK(date_shown(&w));

    /* the user hid the date */
    boot(&w, "{\"schema\":1,\"widget_type\":\"clock\",\"position\":{\"x\":8,\"y\":8},\"size\":{\"width\":280,\"height\":160},"
             "\"config\":{\"show_date\":\"false\"}}");
    CHECK_STR(config_of(&w, "show_date"), "false");
    CHECK(!date_shown(&w));
    CHECK_STR(config_of(&w, "style"), "paper");
    widget_config_list_free(w.config);
}

static void test_writing(void)
{
    widget_t w = { 0 };
    cJSON *j;

    /* placed by a PUT that changes no setting: no config */
    boot(&w, NULL);
    j = write_instance(&w);
    CHECK(j != NULL);
    CHECK(cJSON_GetObjectItemCaseSensitive(j, "config") == NULL);
    cJSON_Delete(j);

    /* the date hidden: written, and nothing else */
    put_value(&w, "show_date", "false");
    j = write_instance(&w);
    CHECK_STR(written_config(j, "show_date"), "false");
    CHECK(written_config(j, "style") == NULL);
    cJSON_Delete(j);

    /* read back at the next boot */
    char saved[2048];
    snprintf(saved, sizeof saved, "%s", g_written);
    boot(&w, saved);
    CHECK(!date_shown(&w));

    /* shown again: back to the default, not written */
    put_value(&w, "show_date", "true");
    j = write_instance(&w);
    CHECK(cJSON_GetObjectItemCaseSensitive(j, "config") == NULL);
    cJSON_Delete(j);

    /* an old instance, loaded and written back: nothing appears */
    boot(&w, "{\"schema\":1,\"widget_type\":\"clock\",\"position\":{\"x\":8,\"y\":8},\"size\":{\"width\":280,\"height\":160},"
             "\"config\":{\"style\":\"block\"}}");
    j = write_instance(&w);
    CHECK_STR(written_config(j, "style"), "block");
    CHECK(written_config(j, "show_date") == NULL);
    cJSON_Delete(j);
    widget_config_list_free(w.config);
}

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        fprintf(stderr, "usage: test_clock_template <template-dir>\n");
        return 2;
    }
    g_template_dir = argv[1];
    setvbuf(stdout, NULL, _IONBF, 0);            /* a sanitizer abort must not swallow the FAIL lines before it */

    test_template();
    test_old_instances();
    test_writing();

    printf("clock template and instances: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
