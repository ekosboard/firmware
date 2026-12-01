#include "UI.h"
#include "EPD.h"
#include "draw_common.h"
#include "system_screens.h"

/* The "Wi-Fi failed" screen of the boot. Built once per boot, in the failure path only. When another
 * screen is loaded it stays allocated (a few KB) until the next call, which replaces it. */
static lv_obj_t *s_wifi_failed_screen = NULL;

/* Builds the screen and loads it: LVGL sends it to the e-paper. The caller waits for the flush
 * (epd_wait_flush_complete). */
void draw_screen_wifi_failed(const char *ssid, const char *reason)
{
    /* A reset confirmation owns the display: wait for the answer rather than replace it (see UI.h) */
    ui_modal_wait_end(UI_MODAL_WAIT_MS);

    if (!lvgl_lock(-1))
        return;

    xEventGroupClearBits(get_epd_event_group(), EPD_EVENT_FLUSH_COMPLETE);

    lv_obj_t *scr = draw_screen_new();
    system_screen_wifi_failed(scr, ssid, reason);
    lv_screen_load(scr);

    if (s_wifi_failed_screen != NULL)
        lv_obj_delete(s_wifi_failed_screen);
    s_wifi_failed_screen = scr;

    lvgl_unlock();
}

/* True while the "Wi-Fi failed" screen is the one on the display: a switch press makes the screen
 * manager load another one, which is how the boot knows it can go on. */
bool screen_wifi_failed_is_shown(void)
{
    if (!lvgl_lock(200))
        return true;    /* LVGL is busy drawing: not a reason to take the screen away */

    bool shown = (s_wifi_failed_screen != NULL) && (lv_screen_active() == s_wifi_failed_screen);
    lvgl_unlock();
    return shown;
}
