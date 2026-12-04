/* Splash, variant C (logo unchanged, Wi-Fi line in the footer)
 * Design spec 2026-11-09, section 3.1 and 3.8.
 * When: at boot (INIT_SETUP_UI), the logo alone; the Wi-Fi line comes when the saved network is joined.
 * Data: wifi.ssid (no line at the first boot and when not connected)
 * Every position and size below comes straight from the spec tables. */

#include "UI.h"
#include "icons.h"
#include "draw_common.h"
#include "system_screens.h"

#define LINE_Y          418
#define LINE_H          24
#define ICON_W          22
#define ICON_GAP        9       /* between the icon and the SSID: 330 + 22 + 9 = 361 in the spec */

/* The line is a group (icon and SSID are its children): it appears in ONE area of the e-paper, so one partial
 * refresh and not one per object. */
void system_screen_splash_set_ssid(lv_obj_t *scr, const char *ssid)
{
    if (ssid == NULL || ssid[0] == '\0')
        return;

    char fit[SYSTEM_SCREEN_TEXT_BUF];
    draw_fit_text(fit, sizeof(fit), &roboto_reg_18, ssid, 640);

    int text_w = draw_text_width(&roboto_reg_18, fit);
    int total = ICON_W + ICON_GAP + text_w;
    int x = (800 - total) / 2;

    /* The screen is on the display: every object created on it invalidates its default box at the origin
     * (lv_obj_create), which is one more partial refresh of the e-paper. Invalidation is off while the line is
     * built, then the finished group is invalidated once. */
    lv_display_t *disp = lv_obj_get_display(scr);
    lv_display_enable_invalidation(disp, false);
    lv_obj_t *line = draw_group(scr, "wifi_line", x, LINE_Y, total, LINE_H);
    draw_label_in(line, &symbol_nerdfont_22, ICON_WIFI_WIFI_CHECK, 0, 1);
    draw_label_in(line, &roboto_reg_18, fit, ICON_W + ICON_GAP, 0);
    lv_display_enable_invalidation(disp, true);
    lv_obj_invalidate(line);
}

void system_screen_splash(lv_obj_t *scr, const char *ssid)
{
    draw_logo(scr, "logo", 190, 176, 419, 128);
    system_screen_splash_set_ssid(scr, ssid);
}
