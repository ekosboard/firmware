/* Reset confirmation (network and access reset, factory reset, "restarting")
 * Not in the design spec of 2026-11-09 (ws#4 is open): written for the board recovery (ekos-firmware#56, #28)
 * in the grammar of "Wi-Fi failed": same header, rules, fonts and margins, only glyphs the other system screens
 * use. To be replaced by the designed screen.
 * When: the user holds both buttons for 5 s (network) or 15 s (factory), then answers with one short press
 * within 30 s.
 * Data: the level (UI_RESET_*), nothing else. The confirm button is the top one of the board (switch 2). */

#include "UI.h"
#include "icons.h"
#include "draw_common.h"
#include "system_screens.h"

void system_screen_reset_confirm(lv_obj_t *scr, int mode)
{
    const char *header, *title, *body;
    int header_w, title_w;

    switch (mode)
    {
        case UI_RESET_FACTORY:
            header = "FACTORY RESET";   header_w = 139;
            title = "Factory reset";    title_w = 380;
            body = "EKOS will erase everything: Wi-Fi network, widgets,\nscreens, schedule, name and app access code.";
            break;
        case UI_RESET_RESTARTING:
            header = "RESETTING";       header_w = 96;
            title = "Resetting...";     title_w = 310;
            body = "EKOS restarts in a few seconds,\nthen shows how to connect your phone.";
            break;
        case UI_RESET_NETWORK:
        default:
            header = "NETWORK RESET";   header_w = 144;
            title = "Reset network";    title_w = 414;
            body = "EKOS will forget its Wi-Fi network and its app access code.\nYour widgets and screens are kept.";
            break;
    }

    draw_icon(scr, "hdr_icon", &symbol_nerdfont_22, ICON_SYSTEM_REFRESH, 40, 45, 22, 23);
    draw_label(scr, "hdr_label", &roboto_bold_18, header, 73, 44, header_w, 22);
    draw_label(scr, "hdr_brand", &roboto_bold_18, "EKOS", 716, 44, 44, 22);
    /* rule under the header */
    draw_rect(scr, "hdr_rule", 40, 80, 720, 2);
    draw_label(scr, "title", &roboto_bold_64, title, 38, 100, title_w, 76);
    draw_label_wrap(scr, "body", &roboto_reg_24, body, 40, 200, 720, 60);

    if (mode != UI_RESET_RESTARTING)
    {
        /* The answer: one short press. The top button is switch 2 (GPIO4). */
        draw_label(scr, "confirm", &roboto_bold_28, "Press the TOP button to confirm.", 40, 292, 416, 33);
        draw_label(scr, "cancel", &roboto_reg_24, "Press the other button, or wait 30 s, to cancel.", 40, 336, 487, 29);
        /* rule above the footer */
        draw_rect(scr, "foot_rule", 40, 400, 720, 2);
        draw_label(scr, "foot_hint_label", &roboto_bold_18, "NOTHING IS ERASED UNLESS YOU CONFIRM", 40, 418, 366, 22);
    }
}
