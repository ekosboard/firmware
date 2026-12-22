/* Host test of widget_drawn.c with the REAL simple_date.c (no ESP-IDF, no LVGL): ekos-firmware#67.
 *
 * A widget stored on a screen that is not shown has never been drawn: lv_obj and child are NULL, because only the
 * draw function sets them. The update manager called the data update function of such a widget all the same, and
 * widget_simple_date_update_data() wrote to child->day_of_week_label: LoadProhibited at the first update cycle
 * (board, 2026-12-01: simple_date on screen 0, active screen 1). simple_date, day_weather and stock_chart did not
 * check their child. Since the rework of simple_date (design SPEC 8.5, 2026-12-22) the real simple_date.c checks it
 * (like battery_display and stock_chart): the defect is now reproduced with a stand-in that dereferences its child
 * the way the widgets that still do not check it (day_weather) do, and the real simple_date.c is checked to refuse.
 *
 *   test_widget_drawn            the checks (exit status 0 = all passed)
 *   test_widget_drawn reproduce  calls the data update of a never drawn widget that does not check its child the
 *                                way the update manager did, in a child process: it must die with SIGSEGV (this is
 *                                the defect); and that of the real simple_date, which must come back with ESP_FAIL
 * Usage: sh run-drawn.sh */
#include "widget.h"
#include "widget/simple_date.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

const char *__asan_default_options(void) { return "handle_segv=0:detect_leaks=0"; }
const char *stub_label_text(const lv_obj_t *o);

static int failures, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static widget_t g_simple_date;
esp_err_t get_widget_by_type(const widget_type_t type, widget_t **w)
{
    if (type != WIDGET_TYPE_SIMPLE_DATE)
        return ESP_FAIL;
    *w = &g_simple_date;
    return ESP_OK;
}

static void new_simple_date(void)
{
    g_simple_date = (widget_t){ .type = WIDGET_TYPE_SIMPLE_DATE, .lv_obj = NULL, .child = NULL,
        .pos_x = 10, .pos_y = 10, .width = 250, .height = 200,
        .update_data_function = widget_simple_date_update_data };
}

/* a widget whose update function only counts its calls */
static int g_calls;
static esp_err_t counting_update(void) { g_calls++; return ESP_OK; }
static esp_err_t failing_update(void) { g_calls++; return ESP_FAIL; }

static void test_predicate(void)
{
    int dummy_obj, dummy_child;
    widget_t w = { .lv_obj = NULL, .child = NULL };
    CHECK(!widget_is_drawn(NULL), "NULL is not drawn");
    CHECK(!widget_is_drawn(&w), "never drawn: lv_obj and child NULL");
    w.lv_obj = (lv_obj_t *)&dummy_obj;
    CHECK(!widget_is_drawn(&w), "lv_obj without child is not drawn");
    w.lv_obj = NULL;
    w.child = &dummy_child;
    CHECK(!widget_is_drawn(&w), "child without lv_obj is not drawn");
    w.lv_obj = (lv_obj_t *)&dummy_obj;
    CHECK(widget_is_drawn(&w), "lv_obj and child set: drawn");
}

static void test_run_gate(void)
{
    int dummy_obj, dummy_child;
    widget_t w = { .lv_obj = NULL, .child = NULL, .update_data_function = counting_update };

    g_calls = 0;
    CHECK(widget_run_update_data(&w) == ESP_ERR_INVALID_STATE, "never drawn: refused");
    CHECK(g_calls == 0, "never drawn: the update function was called %d time(s)", g_calls);

    w.lv_obj = (lv_obj_t *)&dummy_obj;
    CHECK(widget_run_update_data(&w) == ESP_ERR_INVALID_STATE, "lv_obj only: refused");
    CHECK(g_calls == 0, "lv_obj only: the update function was called");

    w.child = &dummy_child;
    CHECK(widget_run_update_data(&w) == ESP_OK, "drawn: the result of the update function");
    CHECK(g_calls == 1, "drawn: called once, not %d times", g_calls);

    w.update_data_function = failing_update;
    CHECK(widget_run_update_data(&w) == ESP_FAIL, "drawn: an error of the update function is passed on");

    w.update_data_function = NULL;
    CHECK(widget_run_update_data(&w) == ESP_ERR_INVALID_STATE, "no update function: refused, not called");
    CHECK(widget_run_update_data(NULL) == ESP_ERR_INVALID_STATE, "NULL widget: refused");
}

static void test_real_simple_date(void)
{
    /* The case of the issue: nothing drawn yet. The gate refuses and nothing is dereferenced. */
    new_simple_date();
    CHECK(widget_run_update_data(&g_simple_date) == ESP_ERR_INVALID_STATE, "undrawn simple_date: refused");
    CHECK(g_simple_date.lv_obj == NULL && g_simple_date.child == NULL, "undrawn simple_date: still undrawn");

    /* The real function, called with no gate at all (what the update manager did before the fix): it checks its child. */
    CHECK(widget_simple_date_update_data() == ESP_FAIL, "undrawn simple_date: the update function itself refuses");
    CHECK(widget_simple_date_update() == ESP_FAIL, "undrawn simple_date: the layout update itself refuses");

    /* Drawn by its draw function (as the screen manager does when the screen becomes active): the data update runs
     * and shows the date, as it did before. */
    CHECK(widget_simple_date_draw((lv_obj_t *)&g_simple_date) == ESP_OK, "draw");   /* the screen object is not used by the stub */
    CHECK(widget_is_drawn(&g_simple_date), "drawn after the draw function");
    CHECK(widget_run_update_data(&g_simple_date) == ESP_OK, "drawn simple_date: updated");

    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    char day[16], num[4];
    strftime(day, sizeof day, "%A", &tm);
    strftime(num, sizeof num, "%d", &tm);
    const simple_date_t *c = g_simple_date.child;
    CHECK(strcmp(stub_label_text(c->day_of_week_label), day) == 0, "day of week \"%s\", expected \"%s\"",
            stub_label_text(c->day_of_week_label), day);
    CHECK(strcmp(stub_label_text(c->day_of_month_label), num) == 0, "day of month \"%s\", expected \"%s\"",
            stub_label_text(c->day_of_month_label), num);
}

/* A widget that does not check its child (day_weather, in the tree): the update function the manager used to call with no gate. */
static esp_err_t unchecked_update_data(void)
{
    widget_t *w = NULL;

    get_widget_by_type(WIDGET_TYPE_SIMPLE_DATE, &w);
    const simple_date_t *c = w->child;                 /* NULL: never drawn */
    lv_label_set_text(c->day_of_week_label, "--");     /* the fault */
    return ESP_OK;
}

/* The defect itself: what the update manager did before (the function pointer, no check) on a never drawn widget. */
static int reproduce(void)
{
    pid_t pid = fork();
    if (pid == 0)
    {
        freopen("/dev/null", "w", stderr);
        new_simple_date();
        g_simple_date.update_data_function = unchecked_update_data;
        g_simple_date.update_data_function();       /* run_update_data() before the fix */
        _exit(0);                                   /* reached = no crash */
    }
    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFSIGNALED(status) && WTERMSIG(status) == SIGSEGV)
    {
        printf("reproduced: the data update of a never drawn widget that does not check its child died with SIGSEGV (NULL child)\n");
        return 0;
    }
    printf("NOT reproduced: status 0x%x\n", status);
    return 1;
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "reproduce") == 0)
        return reproduce();

    test_predicate();
    test_run_gate();
    test_real_simple_date();
    printf("%d check(s), %d failure(s)\n", checks, failures);
    return failures != 0;
}
