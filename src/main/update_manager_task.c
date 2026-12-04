#include "EPD.h"
#include "UI.h"
#include "display/lv_display.h"
#include "esp_log.h"
#include "freertos/idf_additions.h"
#include "freertos/projdefs.h"
#include "lv_api_map_v8.h"
#include "main.h"
#include "battery_monitor.h"
#include <stdbool.h>
#include <stdint.h>
#include "esp_timer.h"
#include "esp_wifi.h"
#include "screen_manager.h"
#include "wake_coordinator.h"
#include "widget.h"
#include "widget_schedule.h"

#define MERGE_THRESHOLD_MS 5000  // Regroupe les updates ayant moins de 1s d'écart

static void do_update(widget_t *widget, bool *wifi_required);
static void do_wifi_update(uint64_t current_time, uint32_t *next_update_delay, bool *wifi_required);
static uint32_t time_retry_delay_ms(void);
static void time_retry_advance(void);
static void time_retry_reset(void);
static void wait_time_synced(uint32_t timeout_ms);

/**
 * @brief Task responsible for managing widget updates.
 *
 * This task listens for notifications and updates widgets based on their scheduled
 * update intervals. If multiple widgets have updates scheduled within a short time
 * window, their updates are merged to minimize wake-ups and optimize power consumption.
 *
 * Behavior:
 * - If the elapsed time since the last update exceeds the interval, the widget is updated.
 * - If a widget update is scheduled within `MERGE_THRESHOLD_MS`, it is updated immediately.
 * - Widgets requiring WiFi wait for a connection before updating.
 * - Notifies `power_manager_handle` with the next update delay.
 *
 * @param pvParameters Pointer to the power manager task handle.
 */
void update_manager_task(void *pvParameters)
{
    TaskHandle_t *power_manager_handle = (TaskHandle_t*)pvParameters;
    bool wifi_required_for_update = true;
    bool wifi_required_next_update = false;
    uint32_t next_update_delay = UINT32_MAX;
    uint64_t current_time;
    uint64_t time_until_next_update;
    widget_t *aligned_next = NULL;      /* the widget on the wall clock (the clock) that sets next_update_delay */
    screen_t *screen = NULL;
    widget_node_t *current = NULL;
    display_t *display = get_main_display();

    while (42)
    {
        if (ulTaskNotifyTake(pdTRUE, portMAX_DELAY) != 0)
        {
            ESP_LOGI("UPDATE MANAGER", "GET NOTIF");

            bool time_was_synced = widget_schedule_time_is_synced();
            wifi_mode_t wifi_mode;
            if (!time_was_synced && esp_wifi_get_mode(&wifi_mode) == ESP_OK)
            {
                /* No valid time and the Wi-Fi driver is up (boot, wake of the retry below, press of a
                 * switch): this cycle waits for the connection, whatever the widgets need. */
                wifi_required_for_update = true;
            }

            next_update_delay = UINT32_MAX;
            aligned_next = NULL;
            current_time = esp_timer_get_time() / 1000;
            screen = get_active_screen();
            current = screen->widget_display_list;

            while (current != NULL)
            {
                widget_t *widget = current->widget;

                bool interval_expired = widget_schedule_interval_expired(widget, current_time);

                bool first_boot = (widget->update_data_timestamp == 0);

                if (first_boot || (interval_expired && widget_schedule_is_in_window(widget)))
                {
                    // Interval expiré + dans la fenêtre → update normale
                    do_update(widget, &wifi_required_for_update);
                    widget->update_data_timestamp = current_time;
                }

                // Calcul du prochain réveil — délégué à widget_schedule qui combine
                // interval ET contrainte horaire. Toujours calculé, même hors fenêtre,
                // pour que le power_manager se réveille au bon moment.
                time_until_next_update = widget_schedule_ms_until_next_update(widget, current_time);

                ESP_LOGI("UPDATE MANAGER",
                        "Current time: %" PRIu64
                        " | Widget: %s"
                        " | ts: %" PRIu32
                        " | interval: %" PRIu32
                        " | next in: %" PRIu64,
                        current_time,
                        get_widget_type_to_string(widget->type),
                        widget->update_data_timestamp,
                        widget->update_data_interval_ms,
                        time_until_next_update);

                // Merge : uniquement si dans la fenêtre ET pas WIFI_REQUIRED
                if (time_until_next_update < MERGE_THRESHOLD_MS &&
                        !(widget->flag & WIFI_REQUIRED) &&
                        widget_schedule_is_in_window(widget))
                {
                    ESP_LOGI("UPDATE MANAGER", "Merging update for widget scheduled in %" PRIu64 " ms",
                            time_until_next_update);
                    if (lvgl_lock(-1))
                    {
                        widget->update_data_function();
                        lvgl_unlock();
                    }
                    widget->update_data_timestamp = current_time;
                    // Recalcul après merge pour que next_update_delay soit correct
                    time_until_next_update = widget_schedule_ms_until_next_update(widget, current_time);
                }

                if (time_until_next_update < next_update_delay)
                {
                    next_update_delay = (uint32_t)time_until_next_update;
                    wifi_required_next_update = (widget->flag & WIFI_REQUIRED) != 0;
                    aligned_next = widget_schedule_is_aligned(widget) ? widget : NULL;
                }

                current = current->next;
            }

            if (wifi_required_for_update)
            {
                do_wifi_update(current_time, &next_update_delay, &wifi_required_for_update);
            }

            if (widget_schedule_time_is_synced())
            {
                time_retry_reset();
                if (!time_was_synced)
                {
                    /* The time became valid during this cycle: the delays above were computed with the
                     * fake 00:00 and the screen scheduler ran without a real time. Wake again at once so
                     * that both are redone. */
                    ESP_LOGW("UPDATE MANAGER", "Time synced in this cycle: wake again in %d ms", TIME_RESYNC_DELAY_MS);
                    next_update_delay = TIME_RESYNC_DELAY_MS;
                    wifi_required_next_update = false;
                    aligned_next = NULL;
                    /* A widget on the wall clock (the clock) showed "no data" in this cycle: that is not
                     * an update, it must show the time at the next cycle. */
                    for (widget_node_t *node = screen->widget_display_list; node != NULL; node = node->next)
                    {
                        if (widget_schedule_is_aligned(node->widget))
                            node->widget->update_data_timestamp = 0;
                    }
                }
            }
            else
            {
                /* Still no valid time: ask for a Wi-Fi attempt at the next wake, not later than the
                 * retry delay (5, 10, 20, 40 then 60 minutes), so that a router that was not back yet
                 * at the boot is joined when it is. A widget due earlier wakes the board earlier,
                 * without Wi-Fi. */
                uint32_t retry_ms = time_retry_delay_ms();
                if ((next_update_delay & TIMER_MASK) >= retry_ms)
                {
                    next_update_delay = retry_ms;
                    wifi_required_next_update = true;
                    aligned_next = NULL;
                    time_retry_advance();
                }
                ESP_LOGW("UPDATE MANAGER", "Time not synced: next Wi-Fi attempt in at most %" PRIu32 " ms", retry_ms);
            }

            if (wifi_required_next_update)
            {
                next_update_delay |= WIFI_REQUIRED;
                wifi_required_next_update = false;
            }

            /* Battery eco / low: the widget updates come less often (the delay to a screen schedule change
             * is not stretched, it is the other wake-up source). Keeps the WIFI_REQUIRED bit. */
            {
                uint32_t stretched = battery_eco_stretch_ms(next_update_delay & TIMER_MASK);
                if (stretched != (next_update_delay & TIMER_MASK))
                    ESP_LOGW("UPDATE MANAGER", "battery %s: next update in %" PRIu32 " ms instead of %" PRIu32,
                            battery_tier_str(battery_monitor_tier()), stretched, next_update_delay & TIMER_MASK);
                next_update_delay = stretched | (next_update_delay & ~TIMER_MASK);
            }

            // Attendre la fin du flush EPD (signalé par disp_flush_monochrome is_last)
            xEventGroupClearBits(get_epd_event_group(), EPD_EVENT_FLUSH_COMPLETE);
            esp_err_t err = epd_wait_flush_complete(pdMS_TO_TICKS(10000));
            if (err != ESP_OK)
            {
                ESP_LOGW("UPDATE MANAGER", "Flush timeout — continuing");
                vTaskDelay(pdMS_TO_TICKS(5000));
            }

            // Full refresh périodique
            if (epd_full_refresh_needed())
            {
                ESP_LOGI("UPDATE MANAGER", "Triggering periodic full refresh");
                notify_screen_manager(SCREEN_ACTION_FORCE_REFRESH, display->active_screen);
                err = epd_wait_flush_complete(pdMS_TO_TICKS(15000));
                if (err != ESP_OK)
                    ESP_LOGE("UPDATE MANAGER", "Full refresh flush timeout");
            }

            display->display_driver->sleep();

            if (aligned_next != NULL)
            {
                /* The delay of a widget on the wall clock was counted from the start of this cycle, but the
                 * board only goes to sleep now (refresh, e-paper sleep): count it again from the wall clock,
                 * so that the wake-up falls on the minute mark and not a few seconds after it. */
                uint64_t again = widget_schedule_ms_until_next_update(aligned_next, esp_timer_get_time() / 1000);
                if (again > TIMER_MASK)
                    again = TIMER_MASK;
                next_update_delay = (next_update_delay & WIFI_REQUIRED) | (uint32_t)again;
            }

            ESP_LOGI("UPDATE MANAGER",
                    "Send notif: %" PRIu32
                    " | wifi asked: %d",
                    next_update_delay & TIMER_MASK,
                    (next_update_delay & WIFI_REQUIRED) != 0);

            wake_coordinator_set(WAKE_SOURCE_UPDATE_MANAGER, next_update_delay);
        }
    }
}

static void do_update(widget_t *widget, bool *wifi_required_for_update)
{
    if (widget->flag & WIFI_REQUIRED)
    {
        *wifi_required_for_update = true;
    }
    else
    {
        if (lvgl_lock(-1))
        {
            widget->update_data_function();
            lvgl_unlock();
        }
    }
}

static void do_wifi_update(uint64_t current_time, uint32_t *next_update_delay, bool *wifi_required_for_update)
{
    widget_node_t *current = NULL;
    EventBits_t wifi_event_bits = xEventGroupWaitBits(
            s_wifi_event_group,
            WIFI_STA_CONNECTED_BIT | WIFI_STA_FAIL_BIT,
            pdFALSE,
            pdFALSE,
            pdMS_TO_TICKS(15000)
            );

    if (wifi_event_bits & WIFI_STA_CONNECTED_BIT)
    {
        /* SNTP runs in the Wi-Fi event handler, after the bit is set: the windows below need its result. */
        wait_time_synced(TIME_SYNC_WAIT_MS);

        current = get_active_screen()->widget_display_list;
        while (current != NULL)
        {
            widget_t *widget = current->widget;
            if ((widget->flag & WIFI_REQUIRED) && widget_schedule_is_in_window(widget))
            {
                if (lvgl_lock(-1))
                {
                    widget->update_data_function();
                    lvgl_unlock();
                }
                widget->update_data_timestamp = current_time;
            }
            current = current->next;
        }
    }
    *wifi_required_for_update = false;
}

/* Delay of the next Wi-Fi attempt while the time is not valid: TIME_RETRY_FIRST_MS, doubled each time. */
static uint32_t s_time_retry_ms = TIME_RETRY_FIRST_MS;

static uint32_t time_retry_delay_ms(void)
{
    return s_time_retry_ms;
}

static void time_retry_advance(void)
{
    s_time_retry_ms = (s_time_retry_ms * 2 > TIME_RETRY_MAX_MS) ? TIME_RETRY_MAX_MS : s_time_retry_ms * 2;
}

static void time_retry_reset(void)
{
    s_time_retry_ms = TIME_RETRY_FIRST_MS;
}

static void wait_time_synced(uint32_t timeout_ms)
{
    for (uint32_t waited = 0; waited < timeout_ms && !widget_schedule_time_is_synced(); waited += 100)
    {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
