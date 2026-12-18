#ifndef CONFIG_SESSION_H
#define CONFIG_SESSION_H

/* How a configuration session shows that the board is awake for the app (API 0.8.0, /api/system/config/session).
 *
 * Pure logic, no ESP-IDF call: gcc on the host tests it (tests/host/run.sh). The NVS side is config_session_store.h,
 * the route is HTTP_server/api/system/config/cfg_session.c, the use is main/state_handler/state_config_handler.c.
 *
 *   screen  the "Config mode" screen is drawn over the widgets (what the firmware did before 0.8.0, the default)
 *   silent  the widgets stay on the display and a small sign (the gear of the side bar) says the board is awake
 *
 * The setting is read ONCE, when a session opens (a press on a switch). A POST therefore applies to the next session.
 * Anything missing, unknown or damaged in the NVS reads as `screen`: the option is opt-in. */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CONFIG_SESSION_SCREEN = 0,      /* the default: must stay 0 */
    CONFIG_SESSION_SILENT,
} config_session_display_t;

/* The strings of the API (`display`). */
#define CONFIG_SESSION_STR_SCREEN   "screen"
#define CONFIG_SESSION_STR_SILENT   "silent"

/* The value of the NVS or of a request body: exactly "screen" or "silent". Anything else (NULL, empty, another
 * case, a value a later firmware may add) is refused: false, *out untouched. */
bool        config_session_display_parse(const char *s, config_session_display_t *out);

const char *config_session_display_str(config_session_display_t d);

/* What a stored string reads as: NULL (no key), unknown or damaged = CONFIG_SESSION_SCREEN. */
config_session_display_t config_session_display_from_stored(const char *s);

/* ------------------------------------------------------------------------- the decision at the start of a session */

typedef struct {
    config_session_display_t setting;   /* what the user chose (NVS) */
    bool        screen_built_in;        /* CONFIG_EKOS_SYSTEM_SCREEN_CONFIG: the "Config mode" screen exists in this image */
    bool        wifi_connected;         /* the station has an address: the app can reach the board on the network */
    bool        post_update;            /* the window of the first minutes after an OTA update */
    bool        battery_low;            /* tier low or empty, and no USB (battery_ok_for_ota() is false) */
    uint32_t    base_ms;                /* the length of this session if nothing shortens it */
    uint32_t    low_battery_ms;         /* the length of a silent session on a low battery */
} config_session_ctx_t;

typedef struct {
    bool        draw_screen;            /* draw "Config mode" (only possible when it is built in) */
    bool        silent;                 /* the board stays on its widgets: gear, data refresh, battery rule */
    uint32_t    timeout_ms;             /* the length of the session */
    const char *reason;                 /* one short phrase for the log line */
} config_session_plan_t;

/* Where the "Config mode" screen is drawn anyway, whatever the setting (the spec says so):
 *   - the window after an OTA update: the update manager does not run, the widgets would be empty;
 *   - no Wi-Fi: the board is on its setup access point, or has nothing, and the screen is what the user needs.
 * A silent session is the one that stays on the widgets: connected, not after an OTA, and either the user chose
 * `silent` or the image has no "Config mode" screen at all (CONFIG_EKOS_SYSTEM_SCREEN_CONFIG off: the widgets stay
 * anyway, so the board behaves as `silent` whatever is stored, with the same gear, data refresh and battery rule).
 * A silent session lasts at most low_battery_ms when the battery is low or empty and USB is not plugged; every other
 * session is base_ms.
 *
 * The first start of a board that never joined a network does not come here: it takes the CONFIG_BEGIN path, which
 * shows the setup screens and never asks for this decision. */
config_session_plan_t config_session_decide(const config_session_ctx_t *ctx);

/* ------------------------------------------------------------------------- the corner gear of a silent session */

typedef struct {
    bool        silent;                 /* the plan of config_session_decide() is silent */
    bool        system_screen;          /* a screen of the system is on the display (setup, reset confirmation...) */
    bool        side_bar_on_screen;     /* the side bar is on the screen that is shown: it has its own gear */
} config_session_corner_ctx_t;

typedef struct {
    bool        show;                   /* draw the small gear in the corner of the display */
    const char *reason;                 /* one short phrase for the log line */
} config_session_corner_plan_t;

/* The sign of a silent session when no side bar can carry it. One signal, never two: the gear of the side bar (SPEC
 * 4.2) when the bar is on the active screen, otherwise the small gear drawn over everything in the corner. Not
 * drawn when the session is not silent (the "Config mode" screen says it) or when a screen of the system is already
 * on the display (it owns the display and says what the board is doing). */
config_session_corner_plan_t config_session_corner_decide(const config_session_corner_ctx_t *ctx);

#ifdef __cplusplus
}
#endif

#endif
