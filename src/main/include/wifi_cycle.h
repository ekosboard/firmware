#ifndef WIFI_CYCLE_H
#define WIFI_CYCLE_H

/* Wi-Fi decisions of one cycle of the update manager. No ESP-IDF call: gcc on the host tests it (main/tests/host/).
 *
 * The Wi-Fi is started by the power manager at a wake-up, from the WIFI_REQUIRED bit that the update manager sent
 * the cycle before (wake_coordinator). That bit describes the NEXT WIDGET update, not a change of screen: when the
 * screen scheduler wakes the board to switch to a screen whose widget needs the network and has never had data, the
 * bit is 0, the Wi-Fi is off, and the update manager of that same cycle used to wait 15 s for a connection nobody
 * had started, then took the silence for a failure of the widget ("No data" screen, journal 2026-12-07 18:01).
 * The update manager now starts the Wi-Fi itself when it needs it and it is down, and never takes "no attempt" for
 * "attempt failed". */

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    WIFI_CYCLE_SKIP = 0,        /* no widget needs the network in this cycle */
    WIFI_CYCLE_WAIT,            /* the driver is up (started at the wake-up, or at the boot): wait for the link */
    WIFI_CYCLE_START_AND_WAIT   /* the driver is down: start it, then wait for the link */
} wifi_cycle_plan_t;

/* wifi_required: a widget of the active screen is due and needs the network (or the time is not valid).
 * driver_up: the Wi-Fi driver is initialised (esp_wifi_get_mode() == ESP_OK). */
wifi_cycle_plan_t wifi_cycle_plan(bool wifi_required, bool driver_up);

typedef enum {
    WIFI_ATTEMPT_NOT_MADE = 0,  /* the driver was down: nothing says anything about the widgets' data */
    WIFI_ATTEMPT_CONNECTED,
    WIFI_ATTEMPT_FAILED         /* the driver was up and the link did not come (retries used up, or the wait ran out) */
} wifi_attempt_t;

/* What the wait for the link means. driver_up: read AFTER the wait. connected: WIFI_STA_CONNECTED_BIT is set. */
wifi_attempt_t wifi_cycle_attempt(bool driver_up, bool connected);

#ifdef __cplusplus
}
#endif

#endif /* WIFI_CYCLE_H */
