/* Wi-Fi connected
 * Design spec 2026-11-09, section 3.4.
 * When: After WIFI_STA_CONNECTED_BIT in the config state.
 * Data: wifi.ssid
 * Every position and size below comes straight from the spec tables. The footer hint names the gesture,
 * "RESET WI-FI: HOLD BOTH BUTTONS FOR 5 SECONDS" (spec 3.4 of 2026-12-04; about 439 px from x 73, nothing else is in
 * the footer). The gesture is the network reset of main/chord_core.h: both switches held 5 s, then one short press
 * on the top switch to confirm. */

#include "UI.h"
#include "icons.h"
#include "draw_common.h"
#include "system_screens.h"

void system_screen_wifi_connected(lv_obj_t *scr, const char *ssid)
{
    char fit[SYSTEM_SCREEN_TEXT_BUF];
    draw_fit_text(fit, sizeof(fit), &roboto_bold_32, (ssid != NULL) ? ssid : "", 640);

    draw_icon(scr, "hdr_icon", &symbol_nerdfont_22, ICON_WIFI_WIFI_CHECK, 40, 45, 22, 23);
    draw_label(scr, "hdr_label", &roboto_bold_18, "WI-FI", 74, 44, 43, 22);
    draw_label(scr, "hdr_brand", &roboto_bold_18, "EKOS", 716, 44, 44, 22);
    /* rule under the header */
    draw_rect(scr, "hdr_rule", 40, 80, 720, 2);
    draw_label(scr, "title", &roboto_bold_96, "Connected", 36, 97, 466, 113);
    draw_icon(scr, "check", &symbol_nerdfont_96, ICON_SYSTEM_CHECK_CIRCLE_OUTLINE, 664, 106, 96, 98);
    draw_icon(scr, "ssid_icon", &symbol_nerdfont_32, ICON_WIFI_WIFI, 40, 221, 32, 33);
    draw_label(scr, "ssid", &roboto_bold_32, fit, 84, 218, draw_text_width(&roboto_bold_32, fit), 37);
    draw_label_wrap(scr, "body", &roboto_reg_24, "Go back to the EKOS app to finish setting up your display.", 40, 288, 620, 30);
    /* rule above the footer */
    draw_rect(scr, "foot_rule", 40, 400, 720, 2);
    draw_icon(scr, "foot_hint_icon", &symbol_nerdfont_22, ICON_SYSTEM_ARROW_LEFT, 40, 418, 22, 23);
    /* The network reset gesture (main/chord_core.h): both switches held 5 s. ASCII only (the fonts are their own
     * fallback, a missing glyph hangs LVGL). */
    {
        const char *hint = "RESET WI-FI: HOLD BOTH BUTTONS FOR 5 SECONDS";
        draw_label(scr, "foot_hint_label", &roboto_bold_18, hint, 73, 418, draw_text_width(&roboto_bold_18, hint), 22);
    }
}
