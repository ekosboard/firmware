#include "UI.h"
#include "EPD.h"
#include "draw_common.h"
#include "system_screens.h"

/* The two battery screens (see system/battery_low.c and system/battery_empty.c). One screen at a time is ours: a
 * new one replaces the previous one, which is deleted then. When another screen is loaded (the widgets come back)
 * it stays allocated (a few KB) until the next call. */
static lv_obj_t *s_battery_screen = NULL;

/* Builds nothing yet: takes the display, waits for a reset confirmation that owns it, clears the flush flag. */
static bool take_display(void)
{
    /* A reset confirmation owns the display: wait for the answer rather than replace it (see UI.h) */
    ui_modal_wait_end(UI_MODAL_WAIT_MS);

    if (!lvgl_lock(-1))
        return false;

    xEventGroupClearBits(get_epd_event_group(), EPD_EVENT_FLUSH_COMPLETE);
    return true;
}

static void load_and_keep(lv_obj_t *scr)
{
    lv_screen_load(scr);

    if (s_battery_screen != NULL)
        lv_obj_delete(s_battery_screen);
    s_battery_screen = scr;

    lvgl_unlock();
}

/* Builds the screen and loads it: LVGL sends it to the e-paper. The caller waits for the flush
 * (epd_wait_flush_complete). */
void draw_screen_battery_low(int battery_pct)
{
    if (!take_display())
        return;

    lv_obj_t *scr = draw_screen_new();
    system_screen_battery_low(scr, battery_pct);
    load_and_keep(scr);
}

void draw_screen_battery_empty(void)
{
    if (!take_display())
        return;

    lv_obj_t *scr = draw_screen_new();
    system_screen_battery_empty(scr);
    load_and_keep(scr);
}
