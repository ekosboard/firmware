/* Get the EKOS app (page 1 of 2 of the pairing flow)
 * Beyond the spec: a footer hint "1/2  Press a button: Wi-Fi password" (a user was stuck on this page).
 * Design spec 2026-11-09, section 3.2.
 * When: Config mode, before the Wi-Fi pairing page.
 * Data: none (fixed content). The two QR addresses are placeholders.
 * Every position and size below comes straight from the spec tables. */

#include "UI.h"
#include "icons.h"
#include "draw_common.h"
#include "system_screens.h"

void system_screen_get_app(lv_obj_t *scr)
{
    draw_icon(scr, "hdr_icon", &symbol_nerdfont_22, ICON_SYSTEM_CELLPHONE, 36, 45, 22, 23);
    draw_label(scr, "hdr_label", &roboto_bold_18, "GET THE APP", 73, 44, 113, 22);
    draw_label(scr, "hdr_brand", &roboto_bold_18, "EKOS", 716, 44, 44, 22);
    /* rule under the header */
    draw_rect(scr, "hdr_rule", 40, 80, 720, 2);
    draw_label(scr, "title_1", &roboto_bold_64, "Get the", 37, 105, 210, 76);
    draw_label(scr, "title_2", &roboto_bold_64, "EKOS app", 36, 181, 282, 76);
    draw_label_wrap(scr, "body", &roboto_reg_22, "Scan the code that matches your phone. The app guides you through the setup.", 40, 280, 300, 78);
    draw_qr(scr, "qr_ios", 372, 120, 174, "https://ekosboard.com/ios");
    draw_qr(scr, "qr_android", 586, 120, 174, "https://ekosboard.com/android");
    draw_label(scr, "ios_name", &roboto_bold_24, "iPhone", 371, 304, 75, 28);
    draw_label(scr, "ios_store", &roboto_reg_18, "App Store", 372, 335, 79, 22);
    draw_label(scr, "and_name", &roboto_bold_24, "Android", 586, 304, 86, 28);
    draw_label(scr, "and_store", &roboto_reg_18, "Google Play", 585, 335, 94, 22);
    /* rule above the footer */
    draw_rect(scr, "foot_rule", 40, 400, 720, 2);
    draw_label(scr, "foot_help_a", &roboto_reg_18, "Need help?", 39, 418, 90, 22);
    draw_label(scr, "foot_help_b", &roboto_bold_18, "docs.ekosboard.com", 139, 418, 169, 22);
    /* What to do next (not in the spec: the footer had room between "Need help?" and the page dots). A short press on
     * a switch turns to page 2/2 (wifi_ap_flip_setup_page), where the network name and the password are. */
    {
        const char *hint = "1/2  Press a button: Wi-Fi password";
        int w = draw_text_width(&roboto_bold_18, hint);
        draw_label(scr, "foot_hint", &roboto_bold_18, hint, 712 - w, 418, w, 22);
    }
    draw_rect(scr, "page_1", 728, 424, 12, 12);
    draw_frame(scr, "page_2", 748, 424, 12, 12, 2);
}
