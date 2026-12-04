#ifndef OTA_SCREEN_H
#define OTA_SCREEN_H

/* The screen of the update (design spec 3.9): a task that watches the OTA session (ota_context.h) and puts the
 * state on the e-paper: progress (bar and percentage, refreshed every 10 %), progress unknown, restart, failure.
 * It never touches the session; the HTTP routes know nothing of it, except the reboot route, which waits for the
 * restart screen (ota_context_wait_restart_screen). */

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

    /* Starts the task. Once the UI is up (init_ui) and ota_context_init() has run; a second call does nothing. */
    void    ota_screen_task_start(void);

    /* True while an update owns the display (progress, restart): a press on a switch must not replace the screen. */
    bool    ota_screen_busy(void);

#ifdef __cplusplus
}
#endif

#endif
