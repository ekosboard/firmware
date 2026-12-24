#ifndef TIME_FORMAT_STORE_H
#define TIME_FORMAT_STORE_H

/* The time format in the NVS (time_format.h says what it means).
 *
 * NVS namespace "time_format", key "format" = "24h" | "12h" (a string, so that a later value can be added without a
 * migration). A namespace of its own, like "timezone" and "config_mode": the "network and access" reset (5 s) leaves it
 * alone, the factory reset (15 s) erases it (board_reset.c). Nothing stored, an unknown or a damaged value = 24h.
 * Route: /api/system/config/time-format. */

#include "esp_err.h"
#include "time_format.h"

#ifdef __cplusplus
extern "C" {
#endif

    /* First thing after the NVS is usable (app_main, next to timezone_config_apply()): reads the stored value and makes it
     * the one in force (time_format_set_current). Never fails: a board must start whatever the NVS says (logged). */
    void        time_format_store_load(void);

    /* The stored value, 24h when none or unreadable. (The one in force is time_format_current().) */
    time_format_t time_format_store_get(void);

    /* One NVS commit, then makes it the one in force, then calls the change callback. ESP_ERR_INVALID_ARG for a value
     * that is not one of the enum; another error is the NVS: nothing changed then, in the NVS or in RAM. */
    esp_err_t   time_format_store_set(time_format_t f);

    /* Factory reset: forgets the value and puts 24h in force. A board with none is already there. */
    esp_err_t   time_format_store_erase(void);

    /* Called (from the task that set it) after a set has been stored and applied: main uses it to redraw the widgets
     * that show the time of day. One callback; NULL removes it. */
    typedef void (*time_format_changed_cb_t)(void);
    void        time_format_store_set_changed_cb(time_format_changed_cb_t cb);

#ifdef __cplusplus
}
#endif

#endif
