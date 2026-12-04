/* Battery low
 * Design spec 2026-11-09, section 3.6.
 * When: the battery tier becomes "low" (the cell rests below BATTERY_LOW_MV), shown once (draw/screen/battery.c).
 * Data: battery_pct, the real one (battery_logic_mv_to_pct of the median at rest); the e-paper keeps it as drawn.
 * Every position and size below comes straight from the spec tables. */

#include <stdio.h>

#include "UI.h"
#include "icons.h"
#include "draw_common.h"
#include "system_screens.h"

void system_screen_battery_low(lv_obj_t *scr, int battery_pct)
{
    if (battery_pct < 0)
        battery_pct = 0;
    if (battery_pct > 99)
        battery_pct = 99;       /* two digits: the box of the spec; a low battery is never 100 */
    char pct[8];
    snprintf(pct, sizeof(pct), "%d", battery_pct);

    draw_icon(scr, "hdr_icon", &symbol_nerdfont_22, ICON_BATTERY_BATTERY_QUARTER, 40, 45, 22, 23);
    draw_label(scr, "hdr_label", &roboto_bold_18, "BATTERY LOW", 73, 44, 122, 22);
    draw_label(scr, "hdr_brand", &roboto_bold_18, "EKOS", 716, 44, 44, 22);
    /* rule under the header */
    draw_rect(scr, "hdr_rule", 40, 80, 720, 2);
    draw_label(scr, "title", &roboto_bold_96, "Battery low", 34, 97, 487, 113);
    /* battery body: 8 px outline */
    draw_frame(scr, "bat_body", 40, 256, 232, 120, 8);
    /* battery nub */
    draw_rect(scr, "bat_nub", 272, 292, 16, 48);
    /* segments: filled = charge left, outlined = empty */
    draw_rect(scr, "bat_seg_1", 56, 272, 44, 88);
    draw_frame(scr, "bat_seg_2", 108, 272, 44, 88, 2);
    draw_frame(scr, "bat_seg_3", 160, 272, 44, 88, 2);
    draw_frame(scr, "bat_seg_4", 212, 272, 44, 88, 2);
    draw_label(scr, "pct", &roboto_bold_64, pct, 331, 241, 74, 76);
    draw_label(scr, "pct_unit", &roboto_reg_28, "%", 407, 276, 21, 33);
    draw_label_wrap(scr, "body", &roboto_reg_24, "Plug in the USB-C cable\nto charge EKOS.", 336, 326, 424, 60);
    /* rule above the footer */
    draw_rect(scr, "foot_rule", 40, 400, 720, 2);
    draw_label(scr, "foot_help_a", &roboto_reg_18, "Need help?", 39, 418, 90, 22);
    draw_label(scr, "foot_help_b", &roboto_bold_18, "docs.ekosboard.com", 139, 418, 169, 22);
}
