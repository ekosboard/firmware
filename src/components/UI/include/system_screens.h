#ifndef SYSTEM_SCREENS_H
#define SYSTEM_SCREENS_H

/* System screens (boot, pairing, connected, ready, battery, offline, config, no data, update), drawn from the
 * design spec of 2026-11-09 (setup screens) and 2026-12-03 (fiche F11, round 4).
 *
 * Each builder fills the empty screen `scr` (draw_screen_new() in draw_common.h)
 * with absolutely positioned objects; it does not load the screen. Their files are in
 * draw/screen/system/, one per screen. The code that builds, loads and keeps them is
 * draw/screen/system_flow.c (the draw_screen_*() functions of UI.h). */

#include <stdbool.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

    /* Room for a text cut to fit a line (an SSID is at most 32 bytes, plus "...") */
#define SYSTEM_SCREEN_TEXT_BUF  48

    /* ssid: NULL or empty = no Wi-Fi line (the first boot, a network that was not joined) */
    void        system_screen_splash(lv_obj_t *scr, const char *ssid);
    /* Adds the Wi-Fi line to a splash screen built without one: one group, one area of the e-paper. */
    void        system_screen_splash_set_ssid(lv_obj_t *scr, const char *ssid);
    void        system_screen_get_app(lv_obj_t *scr);
    /* The access point of the board: its SSID, its password and the QR string that holds both. */
    void        system_screen_wifi_pairing(lv_obj_t *scr, const char *ssid, const char *password, const char *qr);
    void        system_screen_wifi_connected(lv_obj_t *scr, const char *ssid);
    void        system_screen_ready(lv_obj_t *scr);
    /* battery_pct: the real charge left, 0 to 99 (drawn as it is, the e-paper keeps it) */
    void        system_screen_battery_low(lv_obj_t *scr, int battery_pct);
    void        system_screen_battery_empty(lv_obj_t *scr);
    /* ssid empty: "offline_unknown" (no network saved). reason: one line, omitted when NULL or empty. */
    void        system_screen_offline(lv_obj_t *scr, const char *ssid, const char *reason);
    /* ssid NULL or empty: "config_offline" (no connection). ip: omitted when NULL or empty. */
    void        system_screen_config(lv_obj_t *scr, const char *ssid, const char *ip);
    /* last_hhmm: "14:32", or NULL / empty for "nodata_first" (no update since the boot). */
    void        system_screen_nodata(lv_obj_t *scr, const char *last_hhmm);

    typedef enum {
        SYS_OTA_PROGRESS,   /* bar and percentage */
        SYS_OTA_UNKNOWN,    /* total size unknown: fixed segments, no percentage */
        SYS_OTA_RESTART,    /* "Update installed", 100 %, just before the restart */
        SYS_OTA_FAILED,     /* nothing was changed */
    } sys_ota_view_t;
    /* percent: 0 to 100 (progress). The bar and the number of a progress screen are moved by
     * system_screen_ota_set_percent(), with the LVGL lock held: one invalidated area, one partial refresh. */
    void        system_screen_ota(lv_obj_t *scr, sys_ota_view_t view, int percent);
    bool        system_screen_ota_set_percent(lv_obj_t *scr, int percent);

    /* Not in the design spec: the confirmation of a reset of the board (UI_RESET_*, see UI.h). */
    void        system_screen_reset_confirm(lv_obj_t *scr, int mode);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif
