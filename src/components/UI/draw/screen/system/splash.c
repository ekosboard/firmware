/* Splash, variant C (logo unchanged, Wi-Fi line in the footer)
 * Design spec 2026-11-09, section 3.1 and 3.8.
 * When: At boot. Replaces draw_splash_screen() in a later integration.
 * Data: wifi.ssid (empty line at first boot and when not connected)
 * Every position and size below comes straight from the spec tables. */

#include "UI.h"
#include "icons.h"
#include "draw_common.h"
#include "system_screens.h"

void system_screen_splash(lv_obj_t *scr)
{
    /* example data: wifi.ssid */
    const char *ssid = "Livebox-4A2F";

    draw_logo(scr, "logo", 190, 176, 419, 128);
    draw_icon(scr, "wifi_icon", &symbol_nerdfont_22, ICON_WIFI_WIFI_CHECK, 330, 419, 22, 23);
    draw_label(scr, "wifi_ssid", &roboto_reg_18, ssid, 361, 418, 109, 22);
}
