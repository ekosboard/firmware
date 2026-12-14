#ifndef SIDE_BAR_STATUS_FLAGS_H
#define SIDE_BAR_STATUS_FLAGS_H

/*
 * What the alert box of the side bar (design/SPEC.md 4.2) needs to know and the rest of the firmware knows: whether
 * the board is in config mode, and whether the last Wi-Fi synchronisation failed. Two flags, no ESP-IDF call (gcc on
 * the host tests it, components/widgets/tests/host/run-side-bar.sh).
 *
 * The bar is a snapshot (SPEC 4.2): it reads these flags in the refresh pass that already has something to draw, so
 * a flag that changes while the display is asleep shows at the next refresh. Config mode is the exception that the
 * SPEC asks for (the gear appears when it begins): side_bar_status_refresh() asks the bar to read again now, which the
 * bar does only when it is on the display. The flags live in RAM: a reset forgets them, which is right (a board that
 * restarts has no "last synchronisation" yet).
 *
 * The setters can be called from any task. The bar reads them in the LVGL task.
 */

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The board enters (true) or leaves (false) config mode: the HTTP server is up and the app can reach it. */
void side_bar_status_set_config(bool active);
bool side_bar_status_config(void);

/* How the last Wi-Fi attempt ended: failed (true) or not (false). Called before the board goes to sleep, with the
 * result of the cycle (main/power_manager_task.c), so that the next refresh says it. A cycle without an attempt does
 * not call it: the last answer stays. */
void side_bar_status_set_sync_failed(bool failed);
bool side_bar_status_sync_failed(void);

/* The bar registers what it does to read the flags again at once (NULL when it is erased). */
typedef void (*side_bar_status_listener_t)(void);
void side_bar_status_set_listener(side_bar_status_listener_t listener);

/* Asks the bar to read the flags now, if it is registered: a partial refresh of the STATUS zone. Takes the LVGL lock
 * for a bounded time: call it from a task, never from the LVGL task. */
void side_bar_status_refresh(void);

#ifdef __cplusplus
}
#endif

#endif
