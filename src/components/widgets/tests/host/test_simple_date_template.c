/* Host test of the template of simple_date and of what becomes of the instances that boards already hold. The real loaders
 * (widget_template_loader.c, widget_json.c, widget_schedule.c: the template is validated and applied, an instance is overlaid, an
 * instance is written) run on the real template file src/littlefs/template/simple_date.json, with the file system replaced by a
 * few strings. Usage: test_simple_date_template <template-dir>. Exit status 0 = every check passed.
 *
 * What it settles (the rework of 2026-12-22, design SPEC 8.5): the update schedule did not move (once a day, in the window 00:00 to 01:00,
 * no network), the size and the minimum are those of the SPEC, the widget has no setting, and an instance written by the firmware before
 * the rework loads the same way and is written back the same way. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include "cJSON.h"
#include "widget.h"
#include "filesystem_interface.h"
#include "widget_template_interval.h"
#include "widget_schedule.h"
#include "simple_date_model.h"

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
    return type == WIDGET_TYPE_SIMPLE_DATE ? "simple_date" : "unknown";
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

/* The wall clock of widget_schedule.c: it reads gettimeofday(), and this definition answers instead of the C library's (TZ is UTC). */
static struct timeval g_tv;
int gettimeofday(struct timeval *__restrict tv, void *__restrict tz)
{
    (void)tz;
    *tv = g_tv;
    return 0;
}

static void clock_at(int hour, int min)             /* 3 December 2026, UTC */
{
    struct tm tm;

    memset(&tm, 0, sizeof tm);
    tm.tm_year = 2026 - 1900;
    tm.tm_mon = 11;
    tm.tm_mday = 3;
    tm.tm_hour = hour;
    tm.tm_min = min;
    g_tv.tv_sec = timegm(&tm);
    g_tv.tv_usec = 0;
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
    w->type = WIDGET_TYPE_SIMPLE_DATE;
    g_instance = instance;
    log_reset();
    CHECK(init_widget_from_template(w, "simple_date.json") == ESP_OK);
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
    CHECK_INT(w.width, 250);                            /* the class M, the default size of the SPEC */
    CHECK_INT(w.height, 200);
    CHECK_INT(simple_date_class(w.width, w.height), SIMPLE_DATE_M);
    CHECK_INT(w.pos_x, 10);                             /* unchanged: the SPEC proposes 8,8 (reported, not applied) */
    CHECK_INT(w.pos_y, 10);
    CHECK_INT(w.update_data_interval_ms, 86400u * 1000u);              /* once a day... */
    CHECK_INT(w.update_schedule_start, 0);                             /* ...in the window 00:00 to 01:00 */
    CHECK_INT(w.update_schedule_end, 60);
    CHECK_INT(widget_template_parse_interval_ms("1d"), w.update_data_interval_ms);
    CHECK((w.flag & WIFI_REQUIRED) == 0);               /* no network */
    CHECK(w.config == NULL);                            /* no setting */

    cJSON *tmpl = NULL;
    CHECK(widget_template_read(WIDGET_TYPE_SIMPLE_DATE, &tmpl) == ESP_OK);
    const cJSON *size = cJSON_GetObjectItemCaseSensitive(tmpl, "size");
    const cJSON *min = cJSON_GetObjectItemCaseSensitive(size, "min");
    CHECK(cJSON_IsObject(min));
    CHECK_INT(cJSON_GetObjectItemCaseSensitive(min, "width")->valueint, 170);
    CHECK_INT(cJSON_GetObjectItemCaseSensitive(min, "height")->valueint, 170);
    CHECK_INT(simple_date_class(170, 170), SIMPLE_DATE_S);             /* size.min is the class S */
    CHECK_STR(cJSON_GetObjectItemCaseSensitive(tmpl, "label")->valuestring, "Simple Date");
    CHECK_STR(cJSON_GetObjectItemCaseSensitive(tmpl, "description")->valuestring,
            "The day of the week and the day of the month, in large digits. Fully local, no network required.");
    CHECK(!widget_template_is_user_setting(tmpl, "anything"));
    cJSON_Delete(tmpl);
    widget_config_list_free(w.config);
}

/* An instance stores what the user chose and nothing else (api/schema/widget-instance.schema.json). */
static void test_old_instances(void)
{
    widget_t w = { 0 };

    /* 1. an instance written by the firmware before the rework: position and size, the schedule is the template's */
    boot(&w, "{\"schema\":1,\"widget_type\":\"simple_date\",\"position\":{\"x\":40,\"y\":300},\"size\":{\"width\":250,\"height\":200}}");
    CHECK_INT(w.pos_x, 40);
    CHECK_INT(w.pos_y, 300);
    CHECK_INT(w.width, 250);
    CHECK_INT(w.height, 200);
    CHECK_INT(w.update_data_interval_ms, 86400u * 1000u);
    CHECK_INT(w.update_schedule_start, 0);
    CHECK_INT(w.update_schedule_end, 60);

    /* 2. the oldest shape the loader still reads (no `schema`) */
    boot(&w, "{\"widget_type\":\"simple_date\",\"position\":{\"x\":0,\"y\":0},\"size\":{\"width\":170,\"height\":170}}");
    CHECK_INT(w.width, 170);
    CHECK_INT(simple_date_class(w.width, w.height), SIMPLE_DATE_S);
    CHECK_INT(w.update_schedule_end, 60);

    /* 3. an instance that holds a window and an interval of its own keeps them */
    boot(&w, "{\"schema\":1,\"widget_type\":\"simple_date\",\"position\":{\"x\":8,\"y\":8},\"size\":{\"width\":250,\"height\":200},"
             "\"update_interval\":\"12h\",\"update_schedule\":{\"start\":\"00:00\",\"end\":\"23:59\"}}");
    CHECK_INT(w.update_data_interval_ms, 12u * 3600u * 1000u);
    CHECK_INT(w.update_schedule_start, 0);
    CHECK_INT(w.update_schedule_end, 23 * 60 + 59);

    /* 4. keys of `config` the template does not declare are ignored (an app that sends something for a widget it thinks has settings) */
    boot(&w, "{\"schema\":1,\"widget_type\":\"simple_date\",\"position\":{\"x\":8,\"y\":8},\"size\":{\"width\":250,\"height\":200},"
             "\"config\":{\"nothing\":\"x\"}}");
    CHECK(config_of(&w, "nothing") == NULL);

    /* 5. a size under the minimum of the template is kept as stored (the firmware has no minimum): it draws as the class S */
    boot(&w, "{\"schema\":1,\"widget_type\":\"simple_date\",\"position\":{\"x\":8,\"y\":8},\"size\":{\"width\":120,\"height\":90}}");
    CHECK_INT(w.width, 120);
    CHECK_INT(simple_date_class(w.width, w.height), SIMPLE_DATE_S);

    /* 6. an instance that is not JSON: the template defaults, with a warning */
    boot(&w, "{not json");
    CHECK_INT(w.width, 250);
    CHECK_INT(w.update_schedule_end, 60);
    widget_config_list_free(w.config);
}

static void test_writing(void)
{
    widget_t w = { 0 };
    cJSON *j;

    /* A widget at the template's schedule, placed by a PUT: position and size only. */
    boot(&w, NULL);
    w.pos_x = 20;
    w.pos_y = 30;
    j = write_instance(&w);
    CHECK(j != NULL);
    CHECK_INT(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(j, "position"), "x")->valueint, 20);
    CHECK_INT(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(j, "size"), "width")->valueint, 250);
    CHECK(cJSON_GetObjectItemCaseSensitive(j, "update_schedule") == NULL);
    CHECK(cJSON_GetObjectItemCaseSensitive(j, "update_interval") == NULL);
    CHECK(cJSON_GetObjectItemCaseSensitive(j, "config") == NULL);
    cJSON_Delete(j);

    /* An instance of the old firmware, loaded and written back: the same position and size, still no schedule */
    boot(&w, "{\"schema\":1,\"widget_type\":\"simple_date\",\"position\":{\"x\":8,\"y\":8},\"size\":{\"width\":170,\"height\":170}}");
    j = write_instance(&w);
    CHECK_INT(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(j, "size"), "height")->valueint, 170);
    CHECK(cJSON_GetObjectItemCaseSensitive(j, "update_schedule") == NULL);
    cJSON_Delete(j);

    /* A window of its own is written back as it is */
    boot(&w, "{\"schema\":1,\"widget_type\":\"simple_date\",\"position\":{\"x\":8,\"y\":8},\"size\":{\"width\":250,\"height\":200},"
             "\"update_schedule\":{\"start\":\"00:00\",\"end\":\"03:00\"}}");
    j = write_instance(&w);
    const cJSON *sched = cJSON_GetObjectItemCaseSensitive(j, "update_schedule");
    CHECK(cJSON_IsObject(sched));
    CHECK_STR(cJSON_GetObjectItemCaseSensitive(sched, "end")->valuestring, "03:00");
    cJSON_Delete(j);
    widget_config_list_free(w.config);
}

/* The REAL scheduler (widget_schedule.c) on the widget the real template gives: once a day, in the window 00:00 to 01:00, as before the
 * rework. widget_schedule_ms_until_next_update() is what the update manager asks to know when to wake the board; 0 means "update now".
 * `now` is the uptime of the board in ms (the stamp of the last update is on the same clock); the wall clock is clock_at(). */
static void test_schedule(void)
{
    widget_t w = { 0 };
    const uint64_t H = 3600u * 1000u, MIN = 60u * 1000u, DAY = 24u * H;

    boot(&w, NULL);
    clock_at(12, 0);
    CHECK(!widget_schedule_is_in_window(&w));
    clock_at(0, 0);
    CHECK(widget_schedule_is_in_window(&w));
    clock_at(0, 59);
    CHECK(widget_schedule_is_in_window(&w));
    clock_at(1, 0);
    CHECK(!widget_schedule_is_in_window(&w));                   /* [00:00, 01:00[ */
    clock_at(23, 59);
    CHECK(!widget_schedule_is_in_window(&w));

    /* never updated (the first boot of the day): due at once inside the window, at the opening of the next one outside of it */
    w.update_data_timestamp = 0;
    clock_at(0, 30);
    CHECK_INT(widget_schedule_ms_until_next_update(&w, 1000), 0);
    clock_at(12, 0);
    CHECK_INT(widget_schedule_ms_until_next_update(&w, 1000), 12 * H);
    clock_at(1, 0);
    CHECK_INT(widget_schedule_ms_until_next_update(&w, 1000), 23 * H);
    clock_at(23, 59);
    CHECK_INT(widget_schedule_ms_until_next_update(&w, 1000), 1 * MIN);

    /* updated at 00:05 (uptime 5 000 ms), then the days go by: a wake at the opening of the window finds the interval 5 minutes short and waits
     * for it; at 00:05 the day is complete and the widget is due; at 12:05 it waits for the next opening; with a stamp of the day before and
     * the window open it is due at once */
    w.update_data_timestamp = 5000;
    clock_at(12, 5);
    CHECK_INT(widget_schedule_ms_until_next_update(&w, 5000 + 12 * H), 11 * H + 55 * MIN);
    CHECK(!widget_schedule_interval_expired(&w, 5000 + 12 * H));
    clock_at(0, 0);
    CHECK_INT(widget_schedule_ms_until_next_update(&w, 5000 + 23 * H + 55 * MIN), 5 * MIN);
    CHECK(!widget_schedule_interval_expired(&w, 5000 + 23 * H + 55 * MIN));
    clock_at(0, 5);
    CHECK_INT(widget_schedule_ms_until_next_update(&w, 5000 + DAY), 0);
    CHECK(widget_schedule_interval_expired(&w, 5000 + DAY));
    clock_at(0, 40);
    CHECK_INT(widget_schedule_ms_until_next_update(&w, 5000 + DAY + 35 * MIN), 0);
    clock_at(12, 0);                                            /* a day has passed but the window is shut */
    CHECK_INT(widget_schedule_ms_until_next_update(&w, 5000 + DAY + 12 * H), 12 * H);
    widget_config_list_free(w.config);
}

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        fprintf(stderr, "usage: test_simple_date_template <template-dir>\n");
        return 2;
    }
    g_template_dir = argv[1];
    setenv("TZ", "UTC", 1);                          /* the scheduler reads the local time */
    tzset();

    test_template();
    test_old_instances();
    test_writing();
    test_schedule();

    printf("simple_date template and instances: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
