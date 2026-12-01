#include "UI.h"
#include "EPD.h"
#include "draw_common.h"
#include "system_screens.h"

/* The setup screen of the access point (see system/wifi_pairing.c). Built each time the access point
 * opens; the previous one is deleted then. When another screen is loaded it stays allocated (a few KB,
 * the QR code included) until the next call. */
static lv_obj_t *s_wifi_pairing_screen = NULL;

/* Builds the screen and loads it: LVGL sends it to the e-paper. The caller waits for the flush
 * (epd_wait_flush_complete). */
void draw_screen_wifi_pairing(const char *ssid, const char *password, const char *qr)
{
    /* A reset confirmation owns the display: wait for the answer rather than replace it (see UI.h) */
    ui_modal_wait_end(UI_MODAL_WAIT_MS);

    if (!lvgl_lock(-1))
        return;

    xEventGroupClearBits(get_epd_event_group(), EPD_EVENT_FLUSH_COMPLETE);

    lv_obj_t *scr = draw_screen_new();
    system_screen_wifi_pairing(scr, ssid, password, qr);
    lv_screen_load(scr);

    if (s_wifi_pairing_screen != NULL)
        lv_obj_delete(s_wifi_pairing_screen);
    s_wifi_pairing_screen = scr;

    lvgl_unlock();
}
