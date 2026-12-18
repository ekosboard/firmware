#ifndef CONFIG_SESSION_STORE_H
#define CONFIG_SESSION_STORE_H

/* The display setting of the configuration session in the NVS (config_session.h says what it means).
 *
 * NVS namespace "config_mode", key "display" = "screen" | "silent" (a string, so that a later value can be added
 * without a migration). A namespace of its own, like "timezone": the "network and access" reset (5 s) leaves it
 * alone, the factory reset (15 s) erases it (board_reset.c). Nothing stored = screen.
 * Route: /api/system/config/session. */

#include "config_session.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

    /* The stored value, or CONFIG_SESSION_SCREEN when none, when the key holds anything but a known value or when
     * the NVS cannot be read (logged). Never fails: a session must open whatever the NVS says. */
    config_session_display_t config_session_store_get(void);

    /* Stores one NVS commit. Nothing is changed on an error (ESP_ERR_INVALID_ARG for a value that is not one of
     * the enum, or the NVS error). */
    esp_err_t   config_session_store_set(config_session_display_t d);

    /* Factory reset: forgets the value (back to screen). A board with none is already there. */
    esp_err_t   config_session_store_erase(void);

#ifdef __cplusplus
}
#endif

#endif
