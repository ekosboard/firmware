/* Host test of SNTP.c (fw#68, defect D1): the real file with ESP-IDF replaced by the stand-ins of shim-sntp/ and the stubs
 * below (a virtual esp_timer, a fake esp_netif_sntp that refuses a second client like the real one, an event queue).
 * It checks what the session does with SNTP: the client starts without waiting, a failed session leaves nothing alive for
 * the next one (the old code answered "already initialized" from then on), a late answer is still taken and processed,
 * and the client ends with the Wi-Fi. */

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>

#include "wifi.h"
#include "esp_timer.h"
#include "clock_source.h"
#include "filesystem_interface.h"
#include "timezone_config.h"

static int s_checks, s_failures;
#define CHECK(cond) do { \
        s_checks++; \
        if (!(cond)) { s_failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)

/* ---- logs ---- */
static char g_log[32][160];
static char g_level[32];
static int g_nlog;

void shim_log(char level, const char *tag, const char *fmt, ...)
{
    (void)tag;
    if (g_nlog >= 32)
        return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_log[g_nlog], sizeof(g_log[0]), fmt, ap);
    va_end(ap);
    g_level[g_nlog++] = level;
}

static int count_logs(char level, const char *text)
{
    int n = 0;
    for (int i = 0; i < g_nlog; i++)
        if (g_level[i] == level && strstr(g_log[i], text) != NULL)
            n++;
    return n;
}

/* ---- the virtual timer ---- */
struct esp_timer { esp_timer_cb_t cb; void *arg; bool active; uint64_t deadline_us; };
static struct esp_timer g_timer;
static uint64_t g_now_us;
static int g_timer_creates;

esp_err_t esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *out)
{
    g_timer_creates++;
    g_timer.cb = args->callback;
    g_timer.arg = args->arg;
    g_timer.active = false;
    *out = &g_timer;
    return ESP_OK;
}

esp_err_t esp_timer_start_once(esp_timer_handle_t t, uint64_t timeout_us)
{
    if (t->active)
        return ESP_FAIL;
    t->active = true;
    t->deadline_us = g_now_us + timeout_us;
    return ESP_OK;
}

esp_err_t esp_timer_stop(esp_timer_handle_t t)
{
    if (!t->active)
        return ESP_FAIL;
    t->active = false;
    return ESP_OK;
}

static void advance_ms(uint64_t ms)
{
    const uint64_t end = g_now_us + ms * 1000;
    while (g_timer.active && g_timer.deadline_us <= end)
    {
        g_now_us = g_timer.deadline_us;
        g_timer.active = false;
        g_timer.cb(g_timer.arg);
    }
    g_now_us = end;
}

/* ---- the event loop ---- */
static esp_event_handler_t g_handler;
static int g_registrations;
static int g_pending;

esp_err_t esp_event_handler_register(esp_event_base_t base, int32_t id, esp_event_handler_t handler, void *arg)
{
    (void)base; (void)id; (void)arg;
    g_registrations++;
    g_handler = handler;
    return ESP_OK;
}

esp_err_t esp_event_post(esp_event_base_t base, int32_t id, const void *data, size_t size, uint32_t ticks)
{
    (void)base; (void)id; (void)data; (void)size;
    CHECK(ticks == 0);                  /* posted from the tcpip task: never blocks */
    g_pending++;
    return ESP_OK;
}

/* The system event task runs what was posted. */
static void run_events(void)
{
    while (g_pending > 0)
    {
        g_pending--;
        g_handler(NULL, "EKOS_SNTP_EVENT", 0, NULL);
    }
}

/* ---- esp_netif_sntp: one client at most, like the real one ---- */
static bool g_client_alive;
static esp_sntp_config_t g_client_config;
static int g_inits, g_deinits;
static esp_err_t g_init_result = ESP_OK;
static int g_init_refused;              /* esp_netif_sntp_init() called with a client alive: ESP_ERR_INVALID_STATE */

esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *config)
{
    g_inits++;
    if (g_client_alive)
    {
        g_init_refused++;
        return ESP_ERR_INVALID_STATE;
    }
    if (g_init_result != ESP_OK)
        return g_init_result;
    g_client_alive = true;
    g_client_config = *config;
    return ESP_OK;
}

void esp_netif_sntp_deinit(void)
{
    g_deinits++;
    g_client_alive = false;
}

/* The server answers: lwIP sets the clock, then calls the callback of the live client. */
static void server_answers(time_t t)
{
    CHECK(g_client_alive);
    struct timeval tv = { .tv_sec = t, .tv_usec = 0 };
    if (g_client_alive && g_client_config.sync_cb != NULL)
        g_client_config.sync_cb(&tv);
}

/* ---- what SNTP.c calls ---- */
static int g_notes, g_tz, g_nvs;
static int64_t g_noted_epoch, g_stored;

void clock_source_note_sntp(struct timeval *tv) { g_notes++; g_noted_epoch = tv->tv_sec; }
void timezone_config_apply(void) { g_tz++; }
esp_err_t nvs_setup_state_write_timestamp(int64_t timestamp) { g_nvs++; g_stored = timestamp; return ESP_OK; }

static void reset_counters(void)
{
    g_nlog = 0;
    g_notes = g_tz = g_nvs = 0;
    g_inits = g_deinits = g_init_refused = 0;
}

/* ---- the sessions ---- */

static void test_failed_session_then_next(void)
{
    /* session 1: Got IP, nobody answers */
    CHECK(init_sntp() == ESP_OK);
    CHECK(g_client_alive);
    CHECK(g_client_config.sync_cb != NULL);
    CHECK(!g_client_config.wait_for_sync);          /* nothing waits: no semaphore, no 10 s in the event task */
    CHECK(g_client_config.start);
    CHECK(g_timer.active);
    CHECK(g_registrations == 1);

    advance_ms(9999);
    CHECK(count_logs('E', "Failed to update system time") == 0);
    advance_ms(2);
    CHECK(count_logs('E', "Failed to update system time within 10 s") == 1);
    CHECK(g_client_alive);                           /* it keeps trying for the whole session */
    advance_ms(60000);
    CHECK(count_logs('E', "Failed to update system time") == 1);   /* said once */

    /* the Wi-Fi stops */
    stop_sntp();
    CHECK(!g_client_alive);
    stop_sntp();                                     /* again: nothing */
    CHECK(!g_client_alive);

    /* session 2, and 3: the old code answered "already initialized" to these */
    for (int s = 2; s <= 3; s++)
    {
        g_nlog = 0;
        CHECK(init_sntp() == ESP_OK);
        CHECK(g_client_alive);
        CHECK(g_init_refused == 0);
        CHECK(count_logs('E', "SNTP not started") == 0);
        advance_ms(10001);
        CHECK(count_logs('E', "Failed to update system time") == 1);
        stop_sntp();
    }
    CHECK(g_registrations == 1);                     /* the handler is registered once */
    CHECK(g_timer_creates == 1);                     /* and so is the timer */
    CHECK(g_notes == 0 && g_tz == 0 && g_nvs == 0);  /* nothing succeeded: nothing recorded */
}

static void test_success(void)
{
    reset_counters();
    CHECK(init_sntp() == ESP_OK);
    advance_ms(2300);
    server_answers(1797768201);

    CHECK(g_notes == 1 && g_noted_epoch == 1797768201);     /* the clock source is told at once, in the tcpip task */
    CHECK(g_tz == 0 && g_nvs == 0);                          /* the rest waits for the event task */
    CHECK(g_pending == 1);
    run_events();
    CHECK(g_tz == 1 && g_nvs == 1);
    CHECK(g_stored > 1000000000);                            /* the time of the clock (the host's, here) */
    CHECK(count_logs('I', "The current local date/time is") == 1);

    advance_ms(20000);                                       /* the 10 s mark passes: no failure said */
    CHECK(count_logs('E', "Failed to update system time") == 0);
    CHECK(g_client_alive);                                   /* the client stays for the session */
    CHECK(g_deinits == 1);                                   /* only the clean-up of init_sntp() itself so far */

    stop_sntp();
    CHECK(!g_client_alive);
}

static void test_late_answer(void)
{
    reset_counters();
    CHECK(init_sntp() == ESP_OK);
    advance_ms(12000);
    CHECK(count_logs('E', "Failed to update system time") == 1);
    server_answers(1797768300);                              /* the answer comes after the 10 s: still taken */
    run_events();
    CHECK(g_notes == 1 && g_tz == 1 && g_nvs == 1);
    CHECK(count_logs('I', "The current local date/time is") == 1);
    advance_ms(100000);
    CHECK(count_logs('E', "Failed to update system time") == 1);   /* no second failure line */
    stop_sntp();
}

static void test_success_then_failed_session(void)
{
    /* what a session did must not hide the failure of the next one */
    reset_counters();
    CHECK(init_sntp() == ESP_OK);
    server_answers(1797768400);
    run_events();
    stop_sntp();

    g_nlog = 0;
    CHECK(init_sntp() == ESP_OK);
    advance_ms(10001);
    CHECK(count_logs('E', "Failed to update system time") == 1);
    stop_sntp();
}

static void test_restart_in_session(void)
{
    /* a second Got IP in the same session (a rejoin of the configuration window): a fresh client, never two */
    reset_counters();
    CHECK(init_sntp() == ESP_OK);
    advance_ms(4000);
    CHECK(init_sntp() == ESP_OK);
    CHECK(g_client_alive);
    CHECK(g_init_refused == 0);
    CHECK(g_timer.active);
    advance_ms(9999);                                        /* counted from the second start */
    CHECK(count_logs('E', "Failed to update system time") == 0);
    advance_ms(2);
    CHECK(count_logs('E', "Failed to update system time") == 1);
    stop_sntp();
}

static void test_init_refused(void)
{
    reset_counters();
    g_init_result = ESP_FAIL;
    CHECK(init_sntp() == ESP_FAIL);
    CHECK(!g_client_alive);
    CHECK(count_logs('E', "SNTP not started") == 1);
    CHECK(!g_timer.active);                                  /* no client: no "no answer" line later */
    advance_ms(20000);
    CHECK(count_logs('E', "Failed to update system time") == 0);
    g_init_result = ESP_OK;
    stop_sntp();
}

static void test_stop_without_start(void)
{
    reset_counters();
    stop_sntp();
    CHECK(!g_client_alive);
    CHECK(!g_timer.active);
}

int main(void)
{
    test_failed_session_then_next();
    test_success();
    test_late_answer();
    test_success_then_failed_session();
    test_restart_in_session();
    test_init_refused();
    test_stop_without_start();
    printf("%d checks, %d failures\n", s_checks, s_failures);
    return s_failures ? 1 : 0;
}
