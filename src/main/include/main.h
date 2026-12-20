#ifndef MAIN_H
#define MAIN_H

#include <stdbool.h>
#include <string.h>
#include <stdint.h>
#include "esp_err.h"
#include "filesystem_interface.h"
#include "esp_log.h"

#include "wifi.h"
#include "HTTP_server.h"
#include "HTTPS_request.h"
#include "UI.h"
#include "EPD.h"
#include "filesystem_interface.h"

// Default timeout value for setup_timeout_task
#define DEFAULT_TIMEOUT_MS (60 * 60 * 1000) // 60 min par défaut
// Config window offered after an OTA update, so that the app can read the new version
#define POST_UPDATE_WINDOW_MS (5 * 60 * 1000)
// A silent configuration session (config/session display "silent") lasts this long when the battery is low or empty and USB
// is not plugged, instead of DEFAULT_TIMEOUT_MS: the board stays awake with no screen to tell the user
#define SILENT_LOW_BATTERY_WINDOW_MS (10 * 60 * 1000)
// Setup window: a press on a switch wakes a board that cannot join its network, which then opens its setup
// access point for this long (POST /api/system/config/timeout/extend gives the same time again)
#define SETUP_AP_WINDOW_MS (5 * 60 * 1000)
// How long CONFIG_BEGIN_ISR waits for the station before it opens the setup access point. It stops earlier when
// the attempt ends for good (WIFI_STA_CONNECTED_BIT, or WIFI_STA_FAIL_BIT once the retries are used up), so a
// wrong password or a router that is off does not wait the whole time, and a slow router has time to answer
#define SETUP_STA_WAIT_MS (20 * 1000)

// Without a valid time (the Wi-Fi was never joined since the boot) the update manager asks for a Wi-Fi attempt
// at a wake of its own: first after TIME_RETRY_FIRST_MS, then twice as late each time up to TIME_RETRY_MAX_MS
#define TIME_RETRY_FIRST_MS (5 * 60 * 1000)
#define TIME_RETRY_MAX_MS (60 * 60 * 1000)
// How long a cycle waits for SNTP once the Wi-Fi is connected (SNTP runs in the Wi-Fi event handler after the IP)
#define TIME_SYNC_WAIT_MS (12 * 1000)
// Wake after the time became valid in a cycle: delays and screen schedule are computed again with the real time
#define TIME_RESYNC_DELAY_MS (1000)
// How long the "Wi-Fi failed" screen of the boot stays up before the widgets are drawn (a switch press ends it)
#define WIFI_FAILED_SCREEN_HOLD_MS (30 * 1000)

typedef enum {
    SETUP_UI_TASK = 0,
    SETUP_TIMEOUT_TASK,
    POWER_MANAGER_TASK,
    UPDATE_MANAGER_TASK,
    SCREEN_SCHEDULER_TASK,
    SETUP_TASK_COUNT // Nombre total de tâches
} setup_task_index_t;

void        app_start(void *pvParameters);
esp_err_t   setup_persistent_state(void);
void        setup_ui_tasks(void *pvParameters);
void        setup_network(void *pvParameters);
void        setup_timeout_task(void *pvParameter);
esp_err_t   setup_spi_bus(void);

void        widget_manager_task(void *pvParameters);
/* Fetches the data of the widgets of the active screen that have none yet or whose interval has run out (config
 * state only, in a task of its own, returns at once). The update manager does not run in the config state. */
void        widget_manager_refresh_data(void);
/* The timezone was just changed (timezone_config_set()): redraws at once, in a task of its own, the widgets of the
 * active screen that show the time of day (the ones on the wall clock, and those that need no network); the
 * schedules need nothing, they read the local time at every cycle. Config state only. Returns at once. */
void        widget_manager_timezone_changed(void);
/* The time format changed (API 0.9.0): the same refresh, and the calendars and weather panels also write their hours again
 * from what they hold (no network). Config state only. Returns at once. */
void        widget_manager_time_format_changed(void);
/* The app gave the board the time (API 0.10.0, clock_source): redraws the widgets that show the time of day like a timezone
 * change does, and does it again at the end of the refresh that was running, if one was. Config state only. Returns at once. */
void        widget_manager_clock_changed(void);
void        notify_screen_manager(uint8_t action, uint8_t screen_id);

void        power_manager_task(void *pvParameters);
void        update_manager_task(void *pvParameters);
/* Starts the Wi-Fi in the middle of a cycle (the update manager, when a widget of the screen needs the network and
 * the power manager did not start it at the wake-up); the power manager stops it before the next sleep. */
void        power_manager_start_wifi_now(void);
/* The Wi-Fi is up (started by the init state, or by the power manager or the update manager, and not yet stopped by
 * the power manager): true at the boot, false from the stop that precedes a sleep until the next start. */
bool        power_manager_wifi_is_up(void);

#endif
