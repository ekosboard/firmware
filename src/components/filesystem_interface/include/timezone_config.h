#ifndef TIMEZONE_CONFIG_H
#define TIMEZONE_CONFIG_H

/* The timezone of the board: stored in the NVS, applied to the C library (TZ + tzset()).
 *
 * NVS namespace "timezone", keys "posix_tz" and "iana_tz". A namespace of its own, like the setup access point
 * password: the "network and access" reset (5 s) leaves it alone (a timezone is not a network secret, and a
 * board that changes network does not change place), the factory reset (15 s) erases it (board_reset.c).
 * Nothing stored = Europe/Paris (timezone_posix.h), what the firmware used before the setting existed.
 *
 * Rules and what a string must look like: timezone_posix.h. API: /api/system/config/timezone. */

#include "esp_err.h"
#include "timezone_posix.h"
#include <stdbool.h>

#define TZ_POSIX_BUF    (TZ_POSIX_MAX_LEN + 1)
#define TZ_IANA_BUF     (TZ_IANA_MAX_LEN + 1)

#ifdef __cplusplus
extern "C" {
#endif

    /* What is in use: the stored values, or the default when none (is_default true, iana = Europe/Paris). A stored
     * posix_tz that does not pass tz_posix_check() (a damaged NVS) is treated as none. iana is "" when the last
     * set carried none. Either buffer may be NULL (is_default too). */
    esp_err_t   timezone_config_get(char posix[TZ_POSIX_BUF], char iana[TZ_IANA_BUF], bool *is_default);

    /* Checks, stores (one NVS commit), applies, then calls the change callback. iana NULL or "" = no label.
     * ESP_ERR_INVALID_ARG when posix_tz or iana_tz is refused (reason: *why, may be NULL); nothing is stored or
     * changed then. Another error is an NVS failure: nothing changed either. */
    esp_err_t   timezone_config_set(const char *posix, const char *iana, tz_check_t *why);

    /* setenv("TZ") + tzset() with the stored (or default) zone. First thing after the NVS is usable (app_main), and
     * before the SNTP log line. Returns the zone applied. */
    void        timezone_config_apply(void);

    /* Factory reset: forgets the stored values and applies the default. A board with none is already there. */
    esp_err_t   timezone_config_erase(void);

    /* Called (from the task that set it) after a set has been stored and applied: main uses it to redraw the
     * widgets that show the time of day. One callback; NULL removes it. */
    typedef void (*timezone_changed_cb_t)(void);
    void        timezone_config_set_changed_cb(timezone_changed_cb_t cb);

#ifdef __cplusplus
}
#endif

#endif
