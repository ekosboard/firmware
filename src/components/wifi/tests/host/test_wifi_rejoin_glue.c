/* Host test of wifi_rejoin.c, the glue around the policy (ekos-firmware#72): the real file and the real policy, with
 * ESP-IDF replaced by the stand-ins of shim/ and the stubs below (a virtual clock for esp_timer, counters for the
 * driver). It checks what the glue does with a decision: the order of the calls of a round, what starts and stops the
 * timer, and that nothing reaches the radio when no round is wanted. The timeline of a whole outage is the other test. */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "wifi.h"
#include "esp_timer.h"

static int s_checks, s_failures;

#define CHECK(cond) do { \
        s_checks++; \
        if (!(cond)) { s_failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)

/* ---- the stand-ins ---- */

struct esp_timer { esp_timer_cb_t cb; void *arg; bool active; uint64_t deadline_us; };
static struct esp_timer g_timer;
static uint64_t g_now_us;

esp_err_t esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *out)
{
    g_timer.cb = args->callback;
    g_timer.arg = args->arg;
    g_timer.active = false;
    *out = &g_timer;
    return ESP_OK;
}

esp_err_t esp_timer_start_once(esp_timer_handle_t t, uint64_t timeout_us)
{
    if (t->active)
        return ESP_FAIL;                /* ESP_ERR_INVALID_STATE */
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

/* Runs the clock forward, firing the timer when it is due (the callback may start it again). */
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

static char g_trace[64];
static void trace(char c)
{
    size_t n = strlen(g_trace);
    if (n + 1 < sizeof(g_trace))
    {
        g_trace[n] = c;
        g_trace[n + 1] = '\0';
    }
}

static unsigned g_bits = WIFI_STA_CONNECTED_BIT;     /* stale, as after a link loss */
static EventGroupHandle_t s_dummy;
EventGroupHandle_t s_wifi_event_group = &s_dummy;
EventBits_t xEventGroupClearBits(EventGroupHandle_t g, EventBits_t bits)
{
    (void)g;
    if (bits == (WIFI_STA_CONNECTED_BIT | WIFI_STA_FAIL_BIT))
        trace('C');
    g_bits &= ~bits;
    return g_bits;
}
EventBits_t xEventGroupSetBits(EventGroupHandle_t g, EventBits_t bits)
{
    (void)g;
    g_bits |= bits;
    return g_bits;
}

static wifi_link_info_t g_link = { WIFI_LINK_FAILED, WIFI_LINK_REASON_NETWORK_NOT_FOUND, 201 };
static bool g_started = true, g_ap_open, g_held, g_switching, g_associated;
static esp_err_t g_connect_err = ESP_OK;
static int g_connects, g_link_failed_calls;

void wifi_link_get(wifi_link_info_t *out) { *out = g_link; }
void wifi_link_attempt_begin(void) { trace('B'); g_link.state = WIFI_LINK_CONNECTING; }
void wifi_link_attempt_failed(void) { g_link_failed_calls++; g_link.state = WIFI_LINK_FAILED; }
esp_err_t esp_wifi_connect(void) { trace('X'); g_connects++; return g_connect_err; }
esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t *ap) { (void)ap; return g_associated ? ESP_OK : ESP_ERR_WIFI_NOT_CONNECT; }
bool wifi_sta_is_started(void) { return g_started; }
bool wifi_ap_is_open(void) { return g_ap_open; }
bool wifi_event_sta_is_held(void) { return g_held; }
void wifi_event_single_attempt(void) { trace('S'); }
bool check_wifi_is_switching(void) { return g_switching; }

static void reset(void)
{
    wifi_rejoin_driver_stopped();       /* the module back to "no window", the timer stopped */
    g_timer.active = false;
    g_timer.deadline_us = 0;
    g_now_us = 0;
    g_trace[0] = '\0';
    g_bits = WIFI_STA_CONNECTED_BIT;
    g_link.state = WIFI_LINK_FAILED;
    g_started = true;
    g_ap_open = g_held = g_switching = g_associated = false;
    g_connect_err = ESP_OK;
    g_connects = g_link_failed_calls = 0;
    wifi_rejoin_setup();                /* no-op after the first call: the timer is created once */
}

/* ---- the checks ---- */

static void test_round(void)
{
    reset();
    wifi_rejoin_config_window(true);
    CHECK(g_timer.active && g_timer.deadline_us == 30000ULL * 1000);    /* the link is lost: first round in 30 s */
    advance_ms(29000);
    CHECK(g_connects == 0);

    advance_ms(1500);
    CHECK(g_connects == 1);
    CHECK(strcmp(g_trace, "SCBX") == 0);        /* the budget first, then the bits, then the record, then the radio */
    CHECK((g_bits & WIFI_STA_CONNECTED_BIT) == 0 && (g_bits & WIFI_STA_FAIL_BIT) == 0);   /* the stale "connected" is gone */
    CHECK(g_timer.active);                       /* the next one is armed: 60 s after the round */
    CHECK(g_timer.deadline_us == (30000ULL + 60000ULL) * 1000);

    /* the attempt ends in a failure through the handler (modelled here by its hook): no second timer */
    g_link.state = WIFI_LINK_FAILED;
    wifi_rejoin_note_failed();
    CHECK(g_timer.active && g_timer.deadline_us == (30000ULL + 60000ULL) * 1000);

    advance_ms(60000);
    CHECK(g_connects == 2);
    g_link.state = WIFI_LINK_FAILED;            /* each round ends in a failure, the handler's doing */
    advance_ms(120000);
    CHECK(g_connects == 3);
    CHECK(g_timer.active && g_timer.deadline_us == (30000ULL + 60000ULL + 120000ULL + 120000ULL) * 1000);   /* 2 minutes now */
}

static void test_link_back(void)
{
    reset();
    wifi_rejoin_config_window(true);
    advance_ms(31000);
    CHECK(g_connects == 1 && g_timer.active);

    g_link.state = WIFI_LINK_CONNECTED;         /* GOT_IP */
    wifi_rejoin_note_connected();
    CHECK(!g_timer.active);
    advance_ms(600000);
    CHECK(g_connects == 1);

    /* the link was already up when the timer fired: no round, no new timer */
    reset();
    wifi_rejoin_config_window(true);
    g_link.state = WIFI_LINK_CONNECTED;         /* joined by the handler's own retries */
    advance_ms(31000);
    CHECK(g_connects == 0 && !g_timer.active);
}

static void test_not_now(void)
{
    /* an attempt is running: the timer goes on, the radio is left alone */
    reset();
    wifi_rejoin_config_window(true);
    g_link.state = WIFI_LINK_CONNECTING;
    advance_ms(31000);
    CHECK(g_connects == 0 && g_timer.active && g_trace[0] == '\0');
    g_link.state = WIFI_LINK_FAILED;
    advance_ms(31000);
    CHECK(g_connects == 1);

    /* linked, no address yet */
    reset();
    wifi_rejoin_config_window(true);
    g_associated = true;
    advance_ms(600000);
    CHECK(g_connects == 0 && g_timer.active);

    /* a network switch is in progress */
    reset();
    wifi_rejoin_config_window(true);
    g_switching = true;
    advance_ms(600000);
    CHECK(g_connects == 0 && g_timer.active);
}

static void test_setup_access_point(void)
{
    reset();
    g_ap_open = true;
    g_held = true;
    wifi_rejoin_config_window(true);
    CHECK(!g_timer.active);
    wifi_rejoin_note_failed();
    CHECK(!g_timer.active);
    advance_ms(3600000);
    CHECK(g_connects == 0 && g_trace[0] == '\0');

    reset();
    g_held = true;                               /* the first boot of a board with no network, access point not up yet */
    wifi_rejoin_config_window(true);
    wifi_rejoin_note_failed();
    CHECK(!g_timer.active && g_connects == 0);

    reset();
    g_started = false;
    wifi_rejoin_config_window(true);
    wifi_rejoin_note_failed();
    CHECK(!g_timer.active && g_connects == 0);
}

static void test_window_closed(void)
{
    /* nothing is armed outside a window, whatever the station does: the sleeping board is never woken for this */
    reset();
    wifi_rejoin_note_failed();
    CHECK(!g_timer.active);
    wifi_rejoin_note_connected();
    CHECK(!g_timer.active);

    /* the failure of a timer wake after a window: still nothing */
    reset();
    wifi_rejoin_config_window(true);
    advance_ms(31000);
    CHECK(g_timer.active && g_connects == 1);
    wifi_rejoin_config_window(false);            /* CONFIG_EXIT */
    CHECK(!g_timer.active);
    wifi_rejoin_note_failed();
    CHECK(!g_timer.active);
    advance_ms(3600000);
    CHECK(g_connects == 1);

    /* a timer that fires after the window closed (it was started a moment too late): no round */
    reset();
    wifi_rejoin_config_window(true);
    wifi_rejoin_config_window(false);
    g_timer.active = true;
    g_timer.deadline_us = g_now_us + 1000;
    advance_ms(10);
    CHECK(g_connects == 0 && !g_timer.active);

    /* the Wi-Fi driver is stopped under an armed timer */
    reset();
    wifi_rejoin_config_window(true);
    CHECK(g_timer.active);
    wifi_rejoin_driver_stopped();
    CHECK(!g_timer.active);
    wifi_rejoin_note_failed();
    CHECK(!g_timer.active);
}

static void test_connect_refused(void)
{
    /* esp_wifi_connect() fails (driver not started, no network held): no event will come, the round ends at once */
    reset();
    g_connect_err = 0x3001 + 1;                  /* any error but ESP_ERR_WIFI_CONN */
    wifi_rejoin_config_window(true);
    advance_ms(31000);
    CHECK(g_connects == 1);
    CHECK(g_link_failed_calls == 1);
    CHECK(g_link.state == WIFI_LINK_FAILED);
    CHECK((g_bits & WIFI_STA_FAIL_BIT) != 0);
    CHECK(g_timer.active);                       /* and the next round is still planned */

    /* ESP_ERR_WIFI_CONN is not an error of the round (as in wifi_connect_begin()) */
    reset();
    g_connect_err = ESP_ERR_WIFI_CONN;
    wifi_rejoin_config_window(true);
    advance_ms(31000);
    CHECK(g_connects == 1 && g_link_failed_calls == 0);
}

int main(void)
{
    wifi_rejoin_setup();
    test_round();
    test_link_back();
    test_not_now();
    test_setup_access_point();
    test_window_closed();
    test_connect_refused();
    printf("wifi_rejoin glue: %d checks, %d failures\n", s_checks, s_failures);
    return s_failures ? 1 : 0;
}
