#ifndef SYSTEM_SCREENS_H
#define SYSTEM_SCREENS_H

/* System screens (boot, pairing, battery), drawn from the design spec of 2026-11-09.
 *
 * Each builder fills the empty screen `scr` (draw_screen_new() in draw_common.h)
 * with absolutely positioned objects; it does not load the screen. Their files
 * are in draw/screen/system/, one per screen, and are compiled only when
 * CONFIG_EKOS_UI_PREVIEW is set, until something calls them. */

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

    void        system_screen_splash(lv_obj_t *scr);
    void        system_screen_get_app(lv_obj_t *scr);
    /* The access point of the board: its SSID, its password and the QR string that holds both. */
    void        system_screen_wifi_pairing(lv_obj_t *scr, const char *ssid, const char *password, const char *qr);
    void        system_screen_wifi_connected(lv_obj_t *scr);
    void        system_screen_ready(lv_obj_t *scr);
    /* battery_pct: the real charge left, 0 to 99 (drawn as it is, the e-paper keeps it) */
    void        system_screen_battery_low(lv_obj_t *scr, int battery_pct);
    void        system_screen_battery_empty(lv_obj_t *scr);
    /* Not in the design spec: the boot failure screen, in the grammar of wifi_connected. */
    void        system_screen_wifi_failed(lv_obj_t *scr, const char *ssid, const char *reason);
    /* Not in the design spec either: confirmation of a reset of the board (UI_RESET_*, see UI.h). */
    void        system_screen_reset_confirm(lv_obj_t *scr, int mode);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif
