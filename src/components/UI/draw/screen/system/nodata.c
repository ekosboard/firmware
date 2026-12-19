/* No data (full screen)
 * Design spec 2026-12-03, section 3.12 (fiche F11, round 4): "nodata" and "nodata_first".
 * When: none of the widgets of the active screen got data in the last update cycle.
 * Data: the time HH:MM of the last successful update (NULL or empty: none since the boot, "nodata_first").
 * Every position and size below comes straight from the spec tables. */

#include <stdio.h>

#include "UI.h"
#include "icons.h"
#include "draw_common.h"
#include "system_screens.h"

void system_screen_nodata(lv_obj_t *scr, const char *last_hhmm)
{
    const bool known = (last_hhmm != NULL && last_hhmm[0] != '\0');

    draw_icon(scr, "hdr_icon", &symbol_nerdfont_22, ICON_SYSTEM_CLOUD_DOWNLOAD_MD, 40, 45, 22, 23);
    draw_label(scr, "hdr_label", &roboto_bold_18, "NO DATA", 73, 44, 77, 22);
    draw_label(scr, "hdr_brand", &roboto_bold_18, "EKOS", 716, 44, 44, 22);
    /* rule under the header */
    draw_rect(scr, "hdr_rule", 40, 80, 720, 2);
    draw_label(scr, "title", &roboto_bold_96, "No data", 34, 97, 335, 113);
    draw_icon(scr, "icon", &symbol_nerdfont_96, ICON_SYSTEM_CLOUD_DOWNLOAD_MD, 664, 106, 96, 98);
    draw_icon(scr, "last_icon", &symbol_nerdfont_32, ICON_SYSTEM_REFRESH, 40, 221, 32, 33);

    if (known)
    {
        char last[32];
        snprintf(last, sizeof(last), "Last update %s", last_hhmm);
        draw_label(scr, "last", &roboto_bold_32, last, 84, 218, draw_text_width(&roboto_bold_32, last), 37);
        draw_label_wrap(scr, "body", &roboto_reg_24, "None of your widgets has data to show. EKOS tries again at the next refresh.", 40, 288, 700, 60);
    }
    else
    {
        draw_label(scr, "last", &roboto_bold_32, "No update yet", 84, 218, 200, 37);
        draw_label_wrap(scr, "body", &roboto_reg_24, "EKOS has not updated yet. It tries again at the next refresh.", 40, 288, 700, 30);
    }

    /* rule above the footer */
    draw_rect(scr, "foot_rule", 40, 400, 720, 2);
    draw_icon(scr, "foot_hint_icon", &symbol_nerdfont_22, ICON_SYSTEM_SYNC, 37, 418, 22, 23);
    draw_label(scr, "foot_hint_label", &roboto_bold_18, "UPDATES AT THE NEXT REFRESH", 73, 418, 280, 22);
}
