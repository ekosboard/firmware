#ifndef WIFI_ON_DEMAND_H
#define WIFI_ON_DEMAND_H

/* The network on demand. When the board is awake only for a touch (the touch window, touch_window.h) the Wi-Fi is off: a widget that needs it
 * (http_button) asks here, the window brings the station up, and takes it down again when the window ends. Outside a window nobody offers it:
 * acquire() answers false and the widget does what it always did (waits for the connection a session or a cycle has started).
 *
 * The widgets do not know the power manager: this is the whole contract between them. Pure C, no ESP-IDF call, safe to call from any task.
 *
 *   widget (any task, the LVGL task too)  window (power manager task)
 *   ------------------------------------  ---------------------------
 *                                        wifi_on_demand_open(start)          the window offers the network
 *   wifi_on_demand_acquire()  ---------> start() is called: it only ASKS (a flag), it never blocks
 *                                        the window sees the request and brings the station up, in its own task
 *   ... waits for WIFI_STA_CONNECTED_BIT, sends ...
 *   wifi_on_demand_release()
 *                                        wifi_on_demand_close()              no new acquire; then
 *                                        wifi_on_demand_users() == 0 ?       wait for the users, then stop the station
 *
 * Only the window's task ever starts or stops the station, so a widget never races it. */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Called by acquire() (in the task of the widget, which may be the LVGL task) when the network is wanted. It must return at once: it asks for the
 * station to be brought up (and returns true), it does not do it. False: the request cannot be taken, the acquire fails. */
typedef bool (*wifi_on_demand_start_fn)(void);

/* The window opens its offer. `start` is not NULL. Replaces the offer of an earlier window that was never closed. */
void wifi_on_demand_open(wifi_on_demand_start_fn start);

/* The window ends: no new acquire succeeds. The users that hold it still have to release. */
void wifi_on_demand_close(void);

/* True when an offer is open. */
bool wifi_on_demand_is_open(void);

/* A widget wants the network. False: nobody offers it now (or start() said no): the caller goes on as it did without this, and must NOT release.
 * True: counted as a user, start() has run; the caller releases when it no longer needs the network. */
bool wifi_on_demand_acquire(void);
void wifi_on_demand_release(void);

/* How many users hold the network now: the window waits for zero before it stops the station. */
uint32_t wifi_on_demand_users(void);

#ifdef __cplusplus
}
#endif

#endif /* WIFI_ON_DEMAND_H */
