/* Host test of the Wi-Fi decisions of the update manager (wifi_cycle.c, journal 2026-12-07 18:01).
 *
 * The cycle of update_manager_task.c is replayed with a fake Wi-Fi driver. Scenario of the bug: the board booted
 * (Wi-Fi started by the init state), went to sleep (the power manager stopped the driver), and the screen scheduler
 * wakes it to switch to screen 1, whose google_calendar needs the network and has never had data. The WIFI_REQUIRED
 * bit that started the Wi-Fi at the wake-up was 0 (it describes the next widget update of screen 0). */

#include <stdbool.h>
#include <stdio.h>

#include "wifi_cycle.h"

static int s_checks, s_failures;

#define CHECK(cond) do { \
        s_checks++; \
        if (!(cond)) { s_failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)

typedef enum { DATA_UNKNOWN = 0, DATA_OK, DATA_FAILED } data_state_t;

/* Fake driver: starting it is instant; the link comes only when the router answers (router_ok). */
typedef struct { bool driver_up; bool router_ok; int starts; } fake_wifi_t;

/* The part of do_wifi_update() that decides, with the new code (fixed = true) or the old one (fixed = false: no
 * start, and every wait that ends without the link is a failure). Returns the data state of the widget. */
static data_state_t replay_do_wifi_update(fake_wifi_t *w, bool fixed)
{
    if (fixed && wifi_cycle_plan(true, w->driver_up) == WIFI_CYCLE_START_AND_WAIT)
    {
        w->driver_up = true;
        w->starts++;
    }
    bool connected = w->driver_up && w->router_ok;      /* what the event group holds after the 15 s wait */

    if (connected)
        return DATA_OK;
    if (!fixed)
        return DATA_FAILED;                              /* old: the silence of a Wi-Fi nobody started */
    return wifi_cycle_attempt(w->driver_up, false) == WIFI_ATTEMPT_FAILED ? DATA_FAILED : DATA_UNKNOWN;
}

static void test_plan(void)
{
    CHECK(wifi_cycle_plan(false, false) == WIFI_CYCLE_SKIP);
    CHECK(wifi_cycle_plan(false, true) == WIFI_CYCLE_SKIP);
    CHECK(wifi_cycle_plan(true, true) == WIFI_CYCLE_WAIT);
    CHECK(wifi_cycle_plan(true, false) == WIFI_CYCLE_START_AND_WAIT);
}

static void test_attempt(void)
{
    CHECK(wifi_cycle_attempt(false, false) == WIFI_ATTEMPT_NOT_MADE);
    CHECK(wifi_cycle_attempt(false, true) == WIFI_ATTEMPT_NOT_MADE);     /* a stale bit means nothing without a driver */
    CHECK(wifi_cycle_attempt(true, true) == WIFI_ATTEMPT_CONNECTED);
    CHECK(wifi_cycle_attempt(true, false) == WIFI_ATTEMPT_FAILED);
}

static void test_screen_switch_after_boot(void)
{
    /* The journal: driver stopped, router reachable (it connected in 1.6 s when started) */
    fake_wifi_t old_fw = { .driver_up = false, .router_ok = true };
    CHECK(replay_do_wifi_update(&old_fw, false) == DATA_FAILED);         /* the bug: "No data" with a good router */

    fake_wifi_t fixed = { .driver_up = false, .router_ok = true };
    CHECK(replay_do_wifi_update(&fixed, true) == DATA_OK);
    CHECK(fixed.starts == 1 && fixed.driver_up);
}

static void test_driver_already_up(void)
{
    /* Boot cycle, or a wake with the bit set: the power manager started it, nothing more to start */
    fake_wifi_t w = { .driver_up = true, .router_ok = true };
    CHECK(replay_do_wifi_update(&w, true) == DATA_OK);
    CHECK(w.starts == 0);
}

static void test_router_really_down(void)
{
    /* A real failure stays a failure: the driver was up, the link did not come */
    fake_wifi_t w = { .driver_up = false, .router_ok = false };
    CHECK(replay_do_wifi_update(&w, true) == DATA_FAILED);
    CHECK(w.starts == 1);
}

static void test_no_attempt_is_not_a_failure(void)
{
    /* A driver that could not be started (not reachable in the firmware, ESP_ERROR_CHECK aborts) says nothing */
    CHECK(wifi_cycle_attempt(false, false) != WIFI_ATTEMPT_FAILED);
}

int main(void)
{
    test_plan();
    test_attempt();
    test_screen_switch_after_boot();
    test_driver_already_up();
    test_router_really_down();
    test_no_attempt_is_not_a_failure();
    printf("%d checks, %d failures\n", s_checks, s_failures);
    return s_failures == 0 ? 0 : 1;
}
