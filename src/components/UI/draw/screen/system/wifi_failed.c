/* Wi-Fi failed (boot)
 * Not in the design spec of 2026-11-09: written for the board recovery (ekos-firmware#56) in the
 * grammar of "Wi-Fi connected" (section 3.4): same header, rules, fonts and margins, to be replaced
 * by the designed screen. Only helpers and glyphs that the other system screens use.
 * When: at boot, when the saved network could not be joined (no access point is opened).
 * Data: the saved SSID, one line saying why. */

#include "UI.h"
#include "icons.h"
#include "draw_common.h"
#include "system_screens.h"

void system_screen_wifi_failed(lv_obj_t *scr, const char *ssid, const char *reason)
{
    draw_icon(scr, "hdr_icon", &symbol_nerdfont_22, ICON_WIFI_WIFI_ALERT, 40, 45, 22, 23);
    draw_label(scr, "hdr_label", &roboto_bold_18, "WI-FI", 74, 44, 43, 22);
    draw_label(scr, "hdr_brand", &roboto_bold_18, "EKOS", 716, 44, 44, 22);
    /* rule under the header */
    draw_rect(scr, "hdr_rule", 40, 80, 720, 2);
    draw_label(scr, "title", &roboto_bold_96, "No Wi-Fi", 36, 97, 400, 113);
    draw_icon(scr, "alert", &symbol_nerdfont_96, ICON_WIFI_WIFI_ALERT, 664, 106, 96, 98);
    draw_icon(scr, "ssid_icon", &symbol_nerdfont_32, ICON_WIFI_WIFI, 40, 221, 32, 33);
    draw_label(scr, "ssid", &roboto_bold_32, (ssid != NULL && ssid[0] != '\0') ? ssid : "-", 84, 218, 200, 37);
    draw_label_wrap(scr, "reason", &roboto_reg_24, (reason != NULL) ? reason : "", 40, 276, 720, 30);
    draw_label_wrap(scr, "body", &roboto_reg_24, "EKOS keeps this network saved and tries again later.", 40, 322, 720, 30);
    /* The gesture that opens the setup network (O4): a press on a switch wakes a sleeping board, which
     * then opens it if the network is still out of reach. A press while this screen is up only changes screen. */
    draw_label_wrap(scr, "gesture", &roboto_reg_24, "To use another network: wait 2 minutes, then press a button.", 40, 360, 720, 30);
    /* rule above the footer */
    draw_rect(scr, "foot_rule", 40, 400, 720, 2);
    draw_label(scr, "foot_hint_label", &roboto_bold_18, "PRESS A BUTTON TO SEE YOUR SCREENS", 40, 418, 330, 22);
}
