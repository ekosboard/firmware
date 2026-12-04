/* Builds, loads and keeps the system screens (see system/ (one file per screen) for what each one draws).
 *
 * Every draw_screen_*() builds a new LVGL screen, loads it (LVGL then sends it to the e-paper) and deletes the
 * system screen that was loaded before it. The caller waits for the flush (epd_wait_flush_complete). A screen
 * that another one (a widget screen) replaced stays allocated, a few KB, until the next system screen.
 *
 * Two slots, so that a reset confirmation never deletes the screen it covers: ui_modal_end() loads that screen
 * again when the user cancels (UI.h). The slot of the flow holds every other screen. Only the confirmation of a
 * reset is allowed to replace a modal screen; all the others wait for it (ui_modal_wait_end).
 *
 * A screen is called ONCE: the e-paper keeps it, nothing is redrawn periodically. The only live screen is the
 * progress of an update (draw_screen_ota_percent()), moved at most every 10 % by main/ota_screen_task.c. */

#include "UI.h"
#include "EPD.h"
#include "esp_log.h"
#include "draw_common.h"
#include "system_screens.h"

static const char *TAG = "SYSTEM_SCREENS";

static lv_obj_t         *s_flow_screen = NULL;
static ui_system_kind_t s_flow_kind = UI_SYS_NONE;
static sys_ota_view_t   s_ota_view = SYS_OTA_PROGRESS;
static lv_obj_t         *s_modal_screen = NULL;

/* Takes the display and builds the empty screen. The LVGL lock is held until finish() (or abort). */
static lv_obj_t *begin(bool wait_modal)
{
    /* A reset confirmation owns the display: wait for the answer rather than replace it (see UI.h) */
    if (wait_modal)
        ui_modal_wait_end(UI_MODAL_WAIT_MS);

    if (!lvgl_lock(-1))
        return NULL;

    xEventGroupClearBits(get_epd_event_group(), EPD_EVENT_FLUSH_COMPLETE);
    return draw_screen_new();
}

static void finish(lv_obj_t *scr, ui_system_kind_t kind, const char *name)
{
    draw_screen_report(scr, name);
    lv_screen_load(scr);

    if (kind == UI_SYS_RESET)
    {
        if (s_modal_screen != NULL)
            lv_obj_delete(s_modal_screen);
        s_modal_screen = scr;
    }
    else
    {
        if (s_flow_screen != NULL)
            lv_obj_delete(s_flow_screen);
        s_flow_screen = scr;
        s_flow_kind = kind;
    }
    lvgl_unlock();
}

/* The kind of system screen that is on the display, UI_SYS_NONE when it is a widget screen. */
ui_system_kind_t ui_system_screen_shown(void)
{
    if (!lvgl_lock(200))
        return UI_SYS_NONE;

    lv_obj_t *active = lv_screen_active();
    ui_system_kind_t kind = UI_SYS_NONE;
    if (s_modal_screen != NULL && active == s_modal_screen)
        kind = UI_SYS_RESET;
    else if (s_flow_screen != NULL && active == s_flow_screen)
        kind = s_flow_kind;

    lvgl_unlock();
    return kind;
}

bool screen_offline_is_shown(void)
{
    /* LVGL busy drawing is not a reason to take the screen away */
    if (!lvgl_lock(200))
        return true;
    bool shown = (s_flow_screen != NULL) && (s_flow_kind == UI_SYS_OFFLINE) && (lv_screen_active() == s_flow_screen);
    lvgl_unlock();
    return shown;
}

void draw_screen_splash(const char *ssid)
{
    lv_obj_t *scr = begin(false);
    if (scr == NULL)
        return;
    system_screen_splash(scr, ssid);
    finish(scr, UI_SYS_SPLASH, "splash");
}

/* The Wi-Fi line of the splash, when the saved network is joined: a partial refresh of the footer. Nothing
 * happens when the splash is not the screen on the display. */
void splash_screen_set_wifi_state(const char *ssid)
{
    if (!lvgl_lock(-1))
        return;

    if (s_flow_screen != NULL && s_flow_kind == UI_SYS_SPLASH && lv_screen_active() == s_flow_screen)
    {
        xEventGroupClearBits(get_epd_event_group(), EPD_EVENT_FLUSH_COMPLETE);
        system_screen_splash_set_ssid(s_flow_screen, ssid);
        draw_screen_report(s_flow_screen, "splash line");
    }
    lvgl_unlock();
}

void draw_screen_get_app(void)
{
    lv_obj_t *scr = begin(true);
    if (scr == NULL)
        return;
    system_screen_get_app(scr);
    finish(scr, UI_SYS_GET_APP, "get_app");
}

void draw_screen_wifi_pairing(const char *ssid, const char *password, const char *qr)
{
    lv_obj_t *scr = begin(true);
    if (scr == NULL)
        return;
    system_screen_wifi_pairing(scr, ssid, password, qr);
    finish(scr, UI_SYS_PAIRING, "wifi_pairing");
}

void draw_screen_wifi_connected(const char *ssid)
{
    lv_obj_t *scr = begin(true);
    if (scr == NULL)
        return;
    system_screen_wifi_connected(scr, ssid);
    finish(scr, UI_SYS_CONNECTED, "wifi_connected");
}

void draw_screen_ready(void)
{
    lv_obj_t *scr = begin(true);
    if (scr == NULL)
        return;
    system_screen_ready(scr);
    finish(scr, UI_SYS_READY, "ready");
}

void draw_screen_offline(const char *ssid, const char *reason)
{
    lv_obj_t *scr = begin(true);
    if (scr == NULL)
        return;
    system_screen_offline(scr, ssid, reason);
    finish(scr, UI_SYS_OFFLINE, "offline");
}

void draw_screen_config(const char *ssid, const char *ip)
{
    lv_obj_t *scr = begin(true);
    if (scr == NULL)
        return;
    system_screen_config(scr, ssid, ip);
    finish(scr, UI_SYS_CONFIG, "config");
}

void draw_screen_nodata(const char *last_hhmm)
{
    lv_obj_t *scr = begin(true);
    if (scr == NULL)
        return;
    system_screen_nodata(scr, last_hhmm);
    finish(scr, UI_SYS_NODATA, "nodata");
}

void draw_screen_battery_low(int battery_pct)
{
    lv_obj_t *scr = begin(true);
    if (scr == NULL)
        return;
    system_screen_battery_low(scr, battery_pct);
    finish(scr, UI_SYS_BATTERY, "battery_low");
}

void draw_screen_battery_empty(void)
{
    lv_obj_t *scr = begin(true);
    if (scr == NULL)
        return;
    system_screen_battery_empty(scr);
    finish(scr, UI_SYS_BATTERY, "battery_empty");
}

/* A reset confirmation is the modal screen: it does not wait for another one to end. */
void draw_screen_reset_confirm(int mode)
{
    lv_obj_t *scr = begin(false);
    if (scr == NULL)
        return;
    system_screen_reset_confirm(scr, mode);
    finish(scr, UI_SYS_RESET, "reset_confirm");
}

void draw_screen_ota(sys_ota_view_t view, int percent)
{
    lv_obj_t *scr = begin(true);
    if (scr == NULL)
        return;
    system_screen_ota(scr, view, percent);
    s_ota_view = view;
    finish(scr, UI_SYS_OTA, "ota");
}

/* Moves the bar and the number of the progress screen: one partial refresh of the zone (x 40 to 760, y 220 to
 * 304). False when the progress screen is not the one on the display (nothing was changed). */
bool draw_screen_ota_percent(int percent)
{
    bool done = false;

    if (!lvgl_lock(-1))
        return false;

    if (s_flow_screen != NULL && s_flow_kind == UI_SYS_OTA && s_ota_view == SYS_OTA_PROGRESS &&
            lv_screen_active() == s_flow_screen)
    {
        xEventGroupClearBits(get_epd_event_group(), EPD_EVENT_FLUSH_COMPLETE);
        done = system_screen_ota_set_percent(s_flow_screen, percent);
    }
    else
    {
        ESP_LOGW(TAG, "ota percent %d: the progress screen is not on the display", percent);
    }
    lvgl_unlock();
    return done;
}
