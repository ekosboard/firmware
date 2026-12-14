#include "battery_policy.h"

#include "EPD.h"
#include "UI.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl_tick.h"
#include "screen_manager.h"
#include "sdkconfig.h"

#include <math.h>

#ifdef CONFIG_USE_GT911
#include "gt911.h"
#endif

static const char *TAG = "BATTERY_POLICY";

#define FLUSH_WAIT_MS   12000

void battery_policy_apply(const battery_wake_t *w)
{
    if (w == NULL)
        return;

    switch (w->panel_act)
    {
        case BATTERY_PANEL_ACT_SHOW_LOW:
        {
            int pct = (int)lroundf(w->pct);
            ESP_LOGW(TAG, "tier LOW (median %d mV, %d %%, no USB): battery low screen, once", w->median_mv, pct);
            draw_screen_battery_low(pct);
            epd_wait_flush_complete(pdMS_TO_TICKS(FLUSH_WAIT_MS));
            battery_monitor_panel_shown(BATTERY_PANEL_LOW);
            break;
        }

        case BATTERY_PANEL_ACT_SHOW_EMPTY:
            ESP_LOGW(TAG, "tier EMPTY (median %d mV, no USB): battery empty screen, once", w->median_mv);
            draw_screen_battery_empty();
            epd_wait_flush_complete(pdMS_TO_TICKS(FLUSH_WAIT_MS));
            battery_monitor_panel_shown(BATTERY_PANEL_EMPTY);
            break;

        case BATTERY_PANEL_ACT_RESTORE:
            ESP_LOGW(TAG, "tier %s%s: the widgets come back", battery_tier_str(w->tier), w->usb ? ", USB plugged" : "");
            xEventGroupClearBits(get_epd_event_group(), EPD_EVENT_FLUSH_COMPLETE);
            notify_screen_manager(SCREEN_ACTION_SHOW, get_main_display()->active_screen);
            epd_wait_flush_complete(pdMS_TO_TICKS(FLUSH_WAIT_MS));
            battery_monitor_panel_shown(BATTERY_PANEL_NONE);
            break;

        case BATTERY_PANEL_ACT_NONE:
        default:
            break;
    }
}

void battery_policy_boot_hold(void)
{
    battery_boot_info_t b = battery_monitor_boot();
    if (!b.stay_down)
        return;

    ESP_LOGW(TAG, "start on an empty cell (%d mV, no USB): no Wi-Fi, the board lies down (look every %lu s)",
             b.mv, (unsigned long)(battery_empty_sleep_ms() / 1000));

    bool ui_up = false;
    display_t *display = NULL;

#ifdef CONFIG_USE_GT911
    gt911_enter_sleep(gt911_get());
#endif

    while (b.stay_down)
    {
        if (!b.panel_is_empty)
        {
            /* The e-paper does not show the empty screen yet (a first start, or a cell that went empty while
             * the board was off): bring the UI up, draw it once. A restart that finds the marker skips this and
             * touches neither the e-paper nor LVGL. */
            if (init_ui() == ESP_OK)
            {
                ui_up = true;
                display = get_main_display();
                draw_screen_battery_empty();
                epd_wait_flush_complete(pdMS_TO_TICKS(FLUSH_WAIT_MS));
                battery_monitor_panel_shown(BATTERY_PANEL_EMPTY);
                display->display_driver->sleep();
                b.panel_is_empty = true;
            }
            else
            {
                ESP_LOGE(TAG, "init_ui failed: no screen, the board lies down anyway");
            }
        }

        if (ui_up)
        {
            ui_display_set_ready(false);
            lvgl_tick_stop();
        }

        esp_sleep_enable_timer_wakeup((uint64_t)battery_empty_sleep_ms() * 1000ULL);
        esp_light_sleep_start();

        if (ui_up)
            lvgl_tick_start();

        /* Rest reading, nothing else is running */
        b = battery_monitor_boot();
        if (b.stay_down)
        {
            ESP_LOGI(TAG, "still empty (%d mV), lying down again", b.mv);
            if (b.cut_due)
                battery_policy_cut();       /* does not return when it cuts (or goes to deep sleep) */
        }
    }

    ESP_LOGW(TAG, "%s (%d mV): the start goes on", b.usb ? "USB plugged" : "the cell has recovered", b.mv);

    if (ui_up)
    {
        /* the normal start draws next: the e-paper must be ready as after any wake-up */
        display->display_driver->set_basemap(epd_get_basemap());
        ui_display_set_ready(true);
    }

#ifdef CONFIG_USE_GT911
    gt911_exit_sleep(gt911_get());
#endif
}
