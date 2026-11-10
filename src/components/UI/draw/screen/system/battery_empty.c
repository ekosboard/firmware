/* Battery empty
 * Design spec 2026-11-09, section 3.7.
 * When: Last screen drawn before the protection shutdown.
 * Data: none (no percentage: it would stay on the panel after charging)
 * Every position and size below comes straight from the spec tables. */

#include "UI.h"
#include "icons.h"
#include "draw_common.h"
#include "system_screens.h"

void system_screen_battery_empty(lv_obj_t *scr)
{
    draw_icon(scr, "hdr_icon", &symbol_nerdfont_22, ICON_BATTERY_BATTERY_EMPTY, 40, 45, 22, 23);
    draw_label(scr, "hdr_label", &roboto_bold_18, "BATTERY EMPTY", 73, 44, 144, 22);
    draw_label(scr, "hdr_brand", &roboto_bold_18, "EKOS", 716, 44, 44, 22);
    /* rule under the header */
    draw_rect(scr, "hdr_rule", 40, 80, 720, 2);
    draw_label(scr, "title", &roboto_bold_96, "Battery empty", 34, 97, 607, 113);
    /* battery body: 8 px outline */
    draw_frame(scr, "bat_body", 40, 256, 232, 120, 8);
    /* battery nub */
    draw_rect(scr, "bat_nub", 272, 292, 16, 48);
    draw_icon(scr, "bat_bolt", &symbol_nerdfont_64, ICON_ELEC_LIGHTNING_BOLT, 124, 283, 64, 66);
    draw_label(scr, "lead", &roboto_bold_32, "Plug in to charge", 334, 248, 245, 37);
    draw_label_wrap(scr, "body", &roboto_reg_22, "EKOS switched off to protect\nits battery. Use the USB-C cable.", 336, 300, 424, 52);
    /* rule above the footer */
    draw_rect(scr, "foot_rule", 40, 400, 720, 2);
    draw_label(scr, "foot_help_a", &roboto_reg_18, "Need help?", 39, 418, 90, 22);
    draw_label(scr, "foot_help_b", &roboto_bold_18, "docs.ekosboard.com", 139, 418, 169, 22);
}
