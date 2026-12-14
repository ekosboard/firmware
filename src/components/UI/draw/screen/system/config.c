/* Config mode (the board is awake and reachable by the app)
 * Design spec 2026-12-03, section 3.11 (fiche F11, round 4): "config" and "config_offline".
 * When: a switch woke the board and the station is on the network ("config"); the board is awake and has no
 * Wi-Fi connection ("config_offline", only when the setup access point could not be opened).
 * Data: the SSID of the network and the IP address of the board (the one the app uses). NULL ssid: offline. No
 * count-down: the length of the session is not a datum the board exposes.
 * Every position and size below comes straight from the spec tables. */

#include "UI.h"
#include "icons.h"
#include "draw_common.h"
#include "system_screens.h"

static void (*s_tap_cb)(void);

void ui_config_set_tap_callback(void (*cb)(void))
{
    s_tap_cb = cb;
}

/* A finger that lifts after a tap anywhere on the screen. The press and the release both land here, on the screen
 * object, so nothing of the touch reaches a widget (the widget screen is loaded later, by the callback). */
static void tap_cb(lv_event_t *e)
{
    (void)e;
    if (s_tap_cb != NULL)
        s_tap_cb();
}

/* Every child must let the touch through to the screen: a rule or a label that takes the click would swallow it. */
static void make_children_transparent_to_touch(lv_obj_t *obj)
{
    for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++)
    {
        lv_obj_t *child = lv_obj_get_child(obj, i);
        lv_obj_remove_flag(child, LV_OBJ_FLAG_CLICKABLE);
        make_children_transparent_to_touch(child);
    }
}

void system_screen_config(lv_obj_t *scr, const char *ssid, const char *ip)
{
    const bool online = (ssid != NULL && ssid[0] != '\0');

    draw_icon(scr, "hdr_icon", &symbol_nerdfont_22, ICON_SYSTEM_GEAR, 39, 45, 22, 23);
    draw_label(scr, "hdr_label", &roboto_bold_18, "CONFIG", 73, 44, 64, 22);
    draw_label(scr, "hdr_brand", &roboto_bold_18, "EKOS", 716, 44, 44, 22);
    /* rule under the header */
    draw_rect(scr, "hdr_rule", 40, 80, 720, 2);
    draw_label(scr, "title", &roboto_bold_96, "Config mode", 36, 97, 552, 113);
    draw_icon(scr, "icon", &symbol_nerdfont_96, ICON_SYSTEM_GEAR, 667, 106, 96, 98);

    if (online)
    {
        char fit[SYSTEM_SCREEN_TEXT_BUF];
        draw_icon(scr, "ssid_icon", &symbol_nerdfont_32, ICON_WIFI_WIFI, 40, 221, 32, 33);
        draw_fit_text(fit, sizeof(fit), &roboto_bold_32, ssid, 640);
        draw_label(scr, "ssid", &roboto_bold_32, fit, 84, 218, draw_text_width(&roboto_bold_32, fit), 37);
        if (ip != NULL && ip[0] != '\0')
        {
            draw_icon(scr, "ip_icon", &symbol_nerdfont_32, ICON_SYSTEM_INFO, 40, 265, 32, 33);
            draw_label(scr, "ip", &roboto_bold_32, ip, 84, 262, draw_text_width(&roboto_bold_32, ip), 37);
        }
        draw_label_wrap(scr, "body", &roboto_reg_24, "EKOS is awake. Open the app to change your screens.", 40, 336, 620, 30);
    }
    else
    {
        draw_icon(scr, "ssid_icon", &symbol_nerdfont_32, ICON_WIFI_WIFI_OFF, 40, 221, 32, 33);
        draw_label(scr, "ssid", &roboto_bold_32, "Not connected", 84, 218, 211, 37);
        draw_label_wrap(scr, "body", &roboto_reg_24, "EKOS has no Wi-Fi connection. Use the app to connect it to your network.", 40, 288, 700, 60);
    }

    /* rule above the footer */
    draw_rect(scr, "foot_rule", 40, 400, 720, 2);
    draw_icon(scr, "foot_hint_icon", &symbol_nerdfont_22, ICON_SYSTEM_CLOSE, 40, 418, 22, 23);
    draw_label(scr, "foot_hint_label", &roboto_bold_18, "HOLD THE UP BUTTON TO LEAVE", 73, 418, 278, 22);

    make_children_transparent_to_touch(scr);
    lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(scr, tap_cb, LV_EVENT_CLICKED, NULL);
}
