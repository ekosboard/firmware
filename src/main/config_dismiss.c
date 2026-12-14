#include "config_dismiss.h"

#include "EPD.h"
#include "UI.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "main.h"
#include "screen_manager.h"

static const char *TAG = "CONFIG_DISMISS";

static volatile bool s_busy;

static void dismiss_task(void *arg)
{
    (void)arg;
    display_t *display = get_main_display();

    ESP_LOGI(TAG, "\"Config mode\" dismissed: showing the widgets of screen %u", (unsigned)display->active_screen);
    xEventGroupClearBits(get_epd_event_group(), EPD_EVENT_FLUSH_COMPLETE);
    notify_screen_manager(SCREEN_ACTION_SHOW, display->active_screen);
    epd_wait_flush_complete(pdMS_TO_TICKS(15000));

    /* The update manager does not run in the config state: what is missing is fetched now (after an OTA nothing
     * has been fetched yet) */
    widget_manager_refresh_data();

    s_busy = false;
    vTaskDelete(NULL);
}

/* Starts the dismissal in a task of its own: the caller may be the LVGL task (the tap), which cannot wait for the
 * e-paper, and the input task, which must go on reading the switches. */
static bool dismiss(void)
{
    if (ui_system_screen_shown() != UI_SYS_CONFIG)
        return false;
    if (s_busy)
        return true;                    /* already on its way: the press or tap is still consumed */

    s_busy = true;
    if (xTaskCreate(dismiss_task, "cfg_dismiss", 4096, NULL, 3, NULL) != pdPASS)
    {
        s_busy = false;
        return false;
    }
    return true;
}

bool config_dismiss_press(void)
{
    return dismiss();
}

static void on_tap(void)
{
    ESP_LOGI(TAG, "tap on the config screen");
    dismiss();
}

void config_dismiss_register(void)
{
    ui_config_set_tap_callback(on_tap);
}
