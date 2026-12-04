/* Wi-Fi pairing (page 2 of 2 of the pairing flow)
 * Design spec 2026-11-09, section 3.3.
 * When: Config mode, once the access point is up (wifi_ap_open).
 * Data: the SSID, the password and the QR string of THIS board (ap_identity.h): they differ from one
 * board to the next, so they are arguments here and not constants.
 * Every position and size below comes straight from the spec tables, except the manual-entry row:
 * the spec sized it for the old fixed network name ("EKOS-Connect", 160 px) and a 9-digit password
 * (126 px). The name is now "EKOS-Connect-XXXX" (up to 233 px at roboto_bold_24, measured from the font) and the
 * password 10 characters (up to ~210 px, typically 140), so the PASSWORD column moves right (x 269 -> 298)
 * and the boxes widen. Everything stays left of the QR code (x 528). */

#include <stdio.h>

#include "UI.h"
#include "icons.h"
#include "draw_common.h"
#include "system_screens.h"

void system_screen_wifi_pairing(lv_obj_t *scr, const char *ssid, const char *password, const char *qr)
{
    draw_icon(scr, "hdr_icon", &symbol_nerdfont_22, ICON_WIFI_WIFI, 40, 45, 22, 23);
    draw_label(scr, "hdr_label", &roboto_bold_18, "CONNECT", 73, 44, 83, 22);
    draw_label(scr, "hdr_brand", &roboto_bold_18, "EKOS", 716, 44, 44, 22);
    /* rule under the header */
    draw_rect(scr, "hdr_rule", 40, 80, 720, 2);
    draw_label(scr, "title_1", &roboto_bold_48, "Connect your", 38, 108, 287, 57);
    draw_label(scr, "title_2", &roboto_bold_48, "phone to EKOS", 37, 165, 322, 57);
    draw_label_wrap(scr, "body", &roboto_reg_22, "Scan with your camera, then open the app.", 40, 247, 440, 26);
    draw_qr(scr, "qr_wifi", 528, 120, 232, qr);
    /* rule above the manual-setup values */
    draw_rect(scr, "manual_rule", 40, 295, 440, 2);
    draw_label(scr, "net_label", &roboto_reg_18, "NETWORK", 39, 304, 84, 22);
    draw_label(scr, "net_value", &roboto_bold_24, ssid, 38, 329, draw_text_width(&roboto_bold_24, ssid), 28);
    draw_label(scr, "pass_label", &roboto_reg_18, "PASSWORD", 298, 304, 96, 22);
    draw_label(scr, "pass_value", &roboto_bold_24, password, 297, 329, draw_text_width(&roboto_bold_24, password), 28);
    /* rule above the footer */
    draw_rect(scr, "foot_rule", 40, 400, 720, 2);
    draw_label(scr, "foot_help_a", &roboto_reg_18, "Need help?", 39, 418, 90, 22);
    draw_label(scr, "foot_help_b", &roboto_bold_18, "docs.ekosboard.com", 139, 418, 169, 22);
    /* Beyond the spec (a user was stuck on page 1/2 and could not join a network his phone already knew): the phone
     * keeps the password of an earlier "EKOS-Connect-XXXX" (the name comes from the MAC, the password is drawn again
     * after an erase), and fails without saying why. And the way back. */
    draw_label(scr, "forget_hint", &roboto_reg_18, "Cannot join? Forget this network on your phone, then try again.",
            40, 366, draw_text_width(&roboto_reg_18, "Cannot join? Forget this network on your phone, then try again."), 22);
    {
        const char *hint = "2/2  Press a button: back";
        int w = draw_text_width(&roboto_bold_18, hint);
        draw_label(scr, "foot_hint", &roboto_bold_18, hint, 712 - w, 418, w, 22);
    }
    draw_frame(scr, "page_1", 728, 424, 12, 12, 2);
    draw_rect(scr, "page_2", 748, 424, 12, 12);
}
