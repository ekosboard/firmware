#include "UI.h"
#include "EPD.h"
#include "draw_common.h"
#include "system_screens.h"

/* The confirmation screen of a reset (see system/reset_confirm.c). Built each time it changes (network level,
 * factory level, "restarting"); the previous one is deleted then. When another screen is loaded it stays
 * allocated (a few KB) until the next call. */
static lv_obj_t *s_reset_confirm_screen = NULL;

/* Builds the screen and loads it: LVGL sends it to the e-paper. The caller waits for the flush
 * (epd_wait_flush_complete). */
void draw_screen_reset_confirm(int mode)
{
    if (!lvgl_lock(-1))
        return;

    xEventGroupClearBits(get_epd_event_group(), EPD_EVENT_FLUSH_COMPLETE);

    lv_obj_t *scr = draw_screen_new();
    system_screen_reset_confirm(scr, mode);
    lv_screen_load(scr);

    if (s_reset_confirm_screen != NULL)
        lv_obj_delete(s_reset_confirm_screen);
    s_reset_confirm_screen = scr;

    lvgl_unlock();
}
