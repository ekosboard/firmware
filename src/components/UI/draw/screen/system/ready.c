/* Ready (default screen of an empty layout)
 * Design spec 2026-11-09, section 3.5.
 * When: Until the app places the first widget.
 * Data: none
 * Every position and size below comes straight from the spec tables. */

#include "UI.h"
#include "icons.h"
#include "draw_common.h"
#include "system_screens.h"

void system_screen_ready(lv_obj_t *scr)
{
    draw_icon(scr, "hdr_icon", &symbol_nerdfont_22, ICON_SYSTEM_CHECK_CIRCLE_OUTLINE, 40, 45, 22, 23);
    draw_label(scr, "hdr_label", &roboto_bold_18, "READY", 73, 44, 57, 22);
    draw_label(scr, "hdr_brand", &roboto_bold_18, "EKOS", 716, 44, 44, 22);
    /* rule under the header */
    draw_rect(scr, "hdr_rule", 40, 80, 720, 2);
    draw_label(scr, "title_1", &roboto_bold_64, "Your EKOS", 40, 105, 311, 76);
    draw_label(scr, "title_2", &roboto_bold_64, "is ready.", 37, 181, 245, 76);
    draw_label_wrap(scr, "body", &roboto_reg_22, "Open the app to choose what appears here: up to three screens, each with its own widgets.", 400, 116, 360, 78);
    /* rule above the feature row */
    draw_rect(scr, "rule", 40, 304, 720, 2);
    draw_icon(scr, "feat_icon_1", &symbol_nerdfont_48, ICON_CALENDAR_CALENDAR, 38, 336, 48, 50);
    draw_label(scr, "feat_label_1", &roboto_bold_18, "CALENDAR", 39, 401, 93, 22);
    draw_icon(scr, "feat_icon_2", &symbol_nerdfont_48, ICON_WEATHER_FEW_CLOUDS, 182, 341, 48, 50);
    draw_label(scr, "feat_label_2", &roboto_bold_18, "WEATHER", 184, 401, 84, 22);
    draw_icon(scr, "feat_icon_3", &symbol_nerdfont_48, ICON_HOME_HOME_THERMOMETER, 328, 336, 48, 50);
    draw_label(scr, "feat_label_3", &roboto_bold_18, "CLIMATE", 327, 401, 76, 22);
    draw_icon(scr, "feat_icon_4", &symbol_nerdfont_48, ICON_SYSTEM_FINANCE, 472, 336, 48, 50);
    draw_label(scr, "feat_label_4", &roboto_bold_18, "STOCKS", 471, 401, 68, 22);
    draw_icon(scr, "feat_icon_5", &symbol_nerdfont_48, ICON_SYSTEM_VIEW_GRID_PLUS, 616, 336, 48, 50);
    draw_label(scr, "feat_label_5", &roboto_bold_18, "AND MORE", 616, 401, 92, 22);
}
