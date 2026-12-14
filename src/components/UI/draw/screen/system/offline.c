/* Offline (the saved Wi-Fi network could not be joined)
 * Design spec 2026-12-03, section 3.10 (fiche F11, round 4): "offline" and "offline_unknown".
 * It replaces system_screen_wifi_failed() ("No Wi-Fi", written for the board recovery, ekos-firmware#56): same
 * fonts, same texts, the title and the glyph change. Positions are those of the spec tables.
 * When: at boot, when the saved network could not be joined (no access point is opened).
 * Data: the saved SSID (empty: "offline_unknown", no network saved) and one line saying why (omitted when empty). */

#include "UI.h"
#include "icons.h"
#include "draw_common.h"
#include "system_screens.h"

void system_screen_offline(lv_obj_t *scr, const char *ssid, const char *reason)
{
    const bool known = (ssid != NULL && ssid[0] != '\0');

    draw_icon(scr, "hdr_icon", &symbol_nerdfont_22, ICON_WIFI_WIFI_OFF, 40, 45, 22, 23);
    draw_label(scr, "hdr_label", &roboto_bold_18, "WI-FI", 74, 44, 43, 22);
    draw_label(scr, "hdr_brand", &roboto_bold_18, "EKOS", 716, 44, 44, 22);
    /* rule under the header */
    draw_rect(scr, "hdr_rule", 40, 80, 720, 2);
    draw_label(scr, "title", &roboto_bold_96, "Offline", 36, 97, 290, 113);
    draw_icon(scr, "icon", &symbol_nerdfont_96, ICON_WIFI_WIFI_OFF, 664, 106, 96, 98);

    if (known)
    {
        char fit[SYSTEM_SCREEN_TEXT_BUF];
        draw_icon(scr, "ssid_icon", &symbol_nerdfont_32, ICON_WIFI_WIFI, 40, 221, 32, 33);
        draw_fit_text(fit, sizeof(fit), &roboto_bold_32, ssid, 640);
        draw_label(scr, "ssid", &roboto_bold_32, fit, 84, 218, draw_text_width(&roboto_bold_32, fit), 37);
        if (reason != NULL && reason[0] != '\0')
            draw_label(scr, "reason", &roboto_reg_24, reason, 40, 265, draw_text_width(&roboto_reg_24, reason), 30);
        draw_label_wrap(scr, "body", &roboto_reg_24, "EKOS keeps this network saved and tries again later.", 40, 308, 620, 30);
        /* The gesture that opens the setup network (O4): a press on a switch wakes a sleeping board, which
         * then opens it if the network is still out of reach. A press while this screen is up only changes screen. */
        draw_label_wrap(scr, "gesture", &roboto_reg_24, "To use another network: wait 2 minutes, then press a button.", 40, 344, 700, 30);
    }
    else
    {
        draw_icon(scr, "ssid_icon", &symbol_nerdfont_32, ICON_WIFI_WIFI_OFF, 40, 221, 32, 33);
        draw_label(scr, "ssid", &roboto_bold_32, "No network saved", 84, 218, 258, 37);
        draw_label_wrap(scr, "body", &roboto_reg_24, "EKOS has no Wi-Fi network to join.", 40, 308, 620, 30);
        draw_label_wrap(scr, "gesture", &roboto_reg_24, "To set one up: wait 2 minutes, then press a button.", 40, 344, 700, 30);
    }

    /* rule above the footer */
    draw_rect(scr, "foot_rule", 40, 400, 720, 2);
    draw_icon(scr, "foot_hint_icon", &symbol_nerdfont_22, ICON_SYSTEM_ARROW_RIGHT, 40, 418, 22, 23);
    draw_label(scr, "foot_hint_label", &roboto_bold_18, "PRESS A BUTTON TO SEE YOUR SCREENS", 73, 418, 349, 22);
}
