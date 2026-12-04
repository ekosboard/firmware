#ifndef UI_COMPONENT_H
#define UI_COMPONENT_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "epd_interface.h"
#include "filesystem_interface.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "hal/spi_types.h"
#include "esp_err.h"
#include "lvgl.h"
#include "misc/lv_color.h"
#include "misc/lv_types.h"

#include "widget.h"
#include "font.h"

#define LVGL_TICK_PERIOD_MS     1
#define LVGL_TASK_MAX_DELAY_MS  150
#define LVGL_TASK_MIN_DELAY_MS  1
#define LVGL_TASK_STACK_SIZE    (16 * 1024)
#define LVGL_TASK_PRIORITY      10

#define MAX_SCREEN              3 //CONFIG_DISPLAY_SCREEN
#define LAYOUT_TYPE             3 //config un enum pour representer un layout

#define WIDGET_INDEX_PATH_BASE  "widget_index_screen_"
#define WIDGET_INDEX_PATH_EXT   ".json"
#define WIDGET_INDEX_PATH_LEN   30

typedef struct screen_s {
    uint8_t             id;
    lv_obj_t            *lv_screen;
    widget_container_t  containers[LAYOUT_TYPE];
    widget_node_t       *widget_display_list;
    uint16_t            schedule_start;
    uint16_t            schedule_end;
} screen_t;

typedef struct display_s {
    lv_display_t        *lv_display;
    epd_interface_t     *display_driver;
    screen_t            screen[MAX_SCREEN];
    uint8_t             active_screen;
    const widget_t      *widget_info_list;
} display_t;


#ifdef __cplusplus
extern "C" {
#endif

    ////////////////////////////////////////////////////////////////////////////////
    //  EPD MAIN
    ////////////////////////////////////////////////////////////////////////////////
    esp_err_t       init_ui(void);
    esp_err_t       init_lvgl(display_t *display);
    bool            lvgl_lock(int timeout_ms);
    void            lvgl_unlock(void);
    void            lvgl_clear_screen(screen_t *screen, void (*clear)(void));
    void            lvgl_draw_screen(screen_t *screen, void (*clear)(void));
    void            lvgl_switch_screen(screen_t *screen, void (*clear)(void));
    void            lvgl_force_refresh_screen(screen_t *screen, void (*clear)(void));
    /* The screen is what the display shows: loaded in LVGL first if another one (a system screen) is up, then a
     * full refresh. Widgets registered on a screen that is not loaded are only drawn into it (fw#70). */
    void            lvgl_show_screen(screen_t *screen, void (*clear)(void));
    bool            lvgl_screen_is_loaded(screen_t *screen);

    display_t       *get_main_display(void);
    screen_t        *get_active_screen(void);
    esp_err_t       set_active_screen(uint8_t screen_id);


    uint8_t         *epd_get_basemap(void);

    ////////////////////////////////////////////////////////////////////////////////
    //  DISPLAY STATE
    ////////////////////////////////////////////////////////////////////////////////
    /* False from the moment the power manager takes the e-paper to sleep until it has restored its basemap after the
     * wake-up: nothing may be drawn in between (the restore takes about 8 s). True at the start. */
    void            ui_display_set_ready(bool ready);
    bool            ui_display_ready(void);

    /* A "modal" screen (the confirmation of a reset) owns the display: while it is up, notify_screen_manager() takes
     * no request and the pairing / "Wi-Fi failed" screens wait for it to end (ui_modal_wait_end), so that nothing
     * replaces a warning the user has to answer. ui_modal_begin() remembers the screen that is on the display.
     * ui_modal_end() releases the display; it returns true when the screen that was under it was a system screen
     * that is still alive and has been loaded again (the caller waits for the flush), and false when it was a
     * widget screen: the caller redraws the active screen through the screen manager. */
    /* The longest a modal screen can stay up (the hold, the screen, the 30 s window of the user, the redraw) with
     * margin: what the screens that must not replace it wait for. */
#define UI_MODAL_WAIT_MS        (120 * 1000)
    void            ui_modal_begin(void);
    bool            ui_modal_active(void);
    bool            ui_modal_end(void);
    void            ui_modal_wait_end(uint32_t timeout_ms);

    ////////////////////////////////////////////////////////////////////////////////
    //  DRAW
    ////////////////////////////////////////////////////////////////////////////////
    void            fullscreen_qrcode(const char *data);
    void            btn_bottom_left(const char *label);
    void            btn_bottom_right(const char *label);

    ////////////////////////////////////////////////////////////////////////////////
    //  DRAW/SCREEN
    ////////////////////////////////////////////////////////////////////////////////
    void            draw_screen_wifi_config(const char *data);
    /* The setup screen of the access point (ssid, password, qr string of the board): builds it, loads it so
     * that LVGL sends it to the e-paper; the caller waits for the flush (epd_wait_flush_complete). */
    void            draw_screen_wifi_pairing(const char *ssid, const char *password, const char *qr);
    void            draw_screen_wifi_success(const char *data);
    void            draw_screen_wifi_failed(const char *ssid, const char *reason);
    bool            screen_wifi_failed_is_shown(void);
    /* Confirmation of a reset (UI_RESET_*), built and loaded like the other system screens; the caller waits for
     * the flush. Not the designed screen (ws#4 is open). */
#define UI_RESET_NETWORK        1
#define UI_RESET_FACTORY        2
#define UI_RESET_RESTARTING     3
    void            draw_screen_reset_confirm(int mode);
    /* The two battery screens (design spec 3.6 and 3.7), built and loaded like the other system screens; the
     * caller waits for the flush (epd_wait_flush_complete). battery_pct is the real charge left, 0 to 99.
     * Called by the battery policy (main/battery_policy.c) once per episode, never at every wake-up. */
    void            draw_screen_battery_low(int battery_pct);
    void            draw_screen_battery_empty(void);
    void            draw_splash_screen(void);
    void            splash_screen_set_wifi_state(const char *ssid);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif
