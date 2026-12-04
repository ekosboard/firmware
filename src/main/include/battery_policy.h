#ifndef BATTERY_POLICY_H
#define BATTERY_POLICY_H

/* What the firmware does about the battery tiers (battery_monitor.h decides the tier, this acts on the e-paper
 * and on the start). Two call points, both here:
 *   battery_policy_boot_hold()  INIT_SETUP_HW, once the data providers are up: a board that starts on an empty
 *                               cell with no USB lies down again instead of starting the Wi-Fi.
 *   battery_policy_apply()      the power manager, right after the wake-up reading and the e-paper restore:
 *                               the "battery low" / "battery empty" screens, or the widgets coming back.
 * The two screens are draw_screen_battery_low() and draw_screen_battery_empty() (UI.h). The other system screens
 * of fw#38 (ready, get_app, wifi_connected) follow the same pattern (draw/screen/<name>.c, a prototype in UI.h)
 * and do not need anything from this file. */

#include "battery_monitor.h"

#ifdef __cplusplus
extern "C" {
#endif

    /* Returns when the start can go on (USB plugged, or the cell has recovered). May block for hours, in light
     * sleep, with no Wi-Fi. Nothing is cut: the power stays on (GPIO42 is not driven). */
    void battery_policy_boot_hold(void);

    /* Draws what w->panel_act asks for, waits for the flush and tells the monitor. The e-paper must be ready
     * (basemap restored, ui_display_set_ready(true)). */
    void battery_policy_apply(const battery_wake_t *w);

#ifdef __cplusplus
}
#endif

#endif
