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
#include "time_format.h"
#include "widget_schedule.h"
#include "wifi_cycle.h"

#define MERGE_THRESHOLD_MS 5000  // Regroupe les updates ayant moins de 1s d'écart
#define WIDGET_BATCH_MAX   8     // widgets on the wall clock updated together, see update_and_stamp()
#define SCREEN_MANAGER_IDLE_WAIT_MS 30000   // longest wait for the screen manager task at the start of a cycle

static uint64_t run_update_data(widget_t **batch, size_t count);
static void update_and_stamp(widget_t *widget, uint64_t cycle_time);
static uint64_t schedule_time(const widget_t *widget, uint64_t cycle_time);
static void note_update_result(widget_t *widget, esp_err_t err);
static void show_nodata_or_widgets(screen_t *screen);
static void do_update(widget_t *widget, bool *wifi_required, uint64_t cycle_time);
static bool wifi_driver_up(void);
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
            if (!time_was_synced && wifi_driver_up())
            {
                /* No valid time and the Wi-Fi driver is up (boot, wake of the retry below, press of a
                 * switch): this cycle waits for the connection, whatever the widgets need. */
                wifi_required_for_update = true;
            }

            /* The screen that was asked for (the screen scheduler switched to it, a press, the app) is drawn by the screen
             * manager task, which may still be busy with the refresh of the e-paper before it: the widgets of the screen
             * are updated once they are drawn (a widget that is not drawn is not updated and is stamped as if it had been,
             * and a date drawn afterwards would stay at its placeholder until the next interval). Bounded. */
            screen_manager_wait_idle(SCREEN_MANAGER_IDLE_WAIT_MS);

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
                    do_update(widget, &wifi_required_for_update, current_time);
                }

                // Calcul du prochain réveil — délégué à widget_schedule qui combine
                // interval ET contrainte horaire. Toujours calculé, même hors fenêtre,
                // pour que le power_manager se réveille au bon moment.
                time_until_next_update = widget_schedule_ms_until_next_update(widget, schedule_time(widget, current_time));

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
                    update_and_stamp(widget, current_time);
                    // Recalcul après merge pour que next_update_delay soit correct
                    time_until_next_update = widget_schedule_ms_until_next_update(widget, schedule_time(widget, current_time));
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

            /* None of the widgets of the screen has data: "No data" instead of the widgets (design spec 3.12);
             * the widgets come back as soon as one has data again. Once, not at every cycle. */
            show_nodata_or_widgets(screen);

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

/* What each widget last said about its data, to know when none of those of the screen has any (design spec 3.12).
 * Indexed by widget type; UNKNOWN until its first update. */
typedef enum { DATA_UNKNOWN = 0, DATA_OK, DATA_FAILED } data_state_t;
static data_state_t s_data_state[WIDGET_COUNT];
static bool         s_last_ok_valid = false;        /* a widget updated with success since the boot, with a real time */
static uint16_t     s_last_ok_minutes;              /* minutes since midnight at that moment */

static void note_update_result(widget_t *widget, esp_err_t err)
{
    if (widget->type >= WIDGET_COUNT)
        return;
    s_data_state[widget->type] = (err == ESP_OK) ? DATA_OK : DATA_FAILED;
    if (err == ESP_OK && widget_schedule_time_is_synced())
    {
        s_last_ok_minutes = widget_schedule_minutes_now();
        s_last_ok_valid = true;
    }
}

/* The update functions of `count` widgets, in ONE hold of the LVGL lock and with one reading of the wall clock
 * (widget_schedule_batch_begin()); the result of each is kept. A widget that was never drawn has no LVGL object and
 * its update function is not called (widget_run_update_data()): the error says nothing about its data, not counted.
 * Returns the moment the functions ran, after the wait for the lock (a flush of the e-paper holds it for seconds,
 * fw#79), or 0 when the lock was not taken. */
static uint64_t run_update_data(widget_t **batch, size_t count)
{
    uint64_t called_at = 0;
    esp_err_t err[WIDGET_BATCH_MAX];
    bool drawn[WIDGET_BATCH_MAX];

    if (!lvgl_lock(-1))
        return 0;

    called_at = esp_timer_get_time() / 1000;
    widget_schedule_batch_begin();
    for (size_t i = 0; i < count; i++)
    {
        /* Not called at all for a widget that was never drawn: simple_date, day_weather and stock_chart
         * dereference their child, which only the draw function sets (ekos-firmware#67). */
        drawn[i] = widget_is_drawn(batch[i]);
        err[i] = widget_run_update_data(batch[i]);
    }
    widget_schedule_batch_end();
    lvgl_unlock();

    for (size_t i = 0; i < count; i++)
        if (drawn[i])
            note_update_result(batch[i], err[i]);
    return called_at;
}

/* Update a widget and stamp it. A widget on the wall clock (the clock, indoor_climate) is stamped with the moment
 * its update function ran: it shows the minute of THAT moment, and widget_schedule counts the next wake-up from it.
 * The `current_time` of the cycle is taken when the cycle starts, before the widgets ahead of it in the list were
 * updated and their e-paper flush finished (3 to 13 s on the board): stamped with it, the clock was thought to
 * have served the previous minute mark, and the next update was "due 10 s before the mark that had just
 * passed", that is in 0 ms (fw#79). The other widgets keep the time of the cycle.
 *
 * The widgets on the wall clock that are due in this cycle are updated TOGETHER, in one hold of the lock: the flush
 * that follows the first of them holds the lock for 3 to 13 s, and updated one after the other the time in the
 * corner of indoor_climate (ahead of the clock in the list) was taken that long before the clock's, so that the two
 * showed another minute when the minute changed in between (the corner is compared with the clock). Together, they
 * take one time, and one refresh shows them. A widget that is not due (another interval) is left alone. */
static void update_and_stamp(widget_t *widget, uint64_t cycle_time)
{
    widget_t *batch[WIDGET_BATCH_MAX];
    size_t count = 0;

    if (!widget_schedule_is_aligned(widget))
    {
        batch[count++] = widget;
    }
    else
    {
        uint64_t now_ms = esp_timer_get_time() / 1000;
        screen_t *screen = get_active_screen();
        bool listed = false;
        for (widget_node_t *node = (screen != NULL) ? screen->widget_display_list : NULL;
                node != NULL && count < WIDGET_BATCH_MAX; node = node->next)
        {
            widget_t *other = node->widget;
            if (other == widget)
            {
                batch[count++] = other;
                listed = true;
            }
            else if (widget_schedule_is_aligned(other) && !(other->flag & WIFI_REQUIRED) &&
                    widget_schedule_is_in_window(other) &&
                    widget_schedule_ms_until_next_update(other, now_ms) < MERGE_THRESHOLD_MS)
            {
                batch[count++] = other;
            }
        }
        if (!listed)
        {
            /* not on the active screen (cannot happen from the loops below): alone */
            batch[0] = widget;
            count = 1;
        }
    }

    /* Early for a minute mark (the board wakes LEAD before it): wait for it, so that the first draw shows the mark
     * and the widgets are not drawn a second time one flush later. Nothing holds the LVGL lock while we wait. */
    uint32_t wait_ms = 0;
    for (size_t i = 0; i < count; i++)
    {
        uint32_t w = widget_schedule_aligned_wait_ms(batch[i]);
        if (w > wait_ms)
            wait_ms = w;
    }
    if (wait_ms > 0)
    {
        ESP_LOGI("UPDATE MANAGER", "%u widget(s) on the wall clock: waiting %" PRIu32 " ms for the minute mark", (unsigned)count, wait_ms);
        vTaskDelay(pdMS_TO_TICKS(wait_ms));
    }

    uint64_t called_at = run_update_data(batch, count);
    for (size_t i = 0; i < count; i++)
        batch[i]->update_data_timestamp =
            (uint32_t)((called_at != 0 && widget_schedule_is_aligned(batch[i])) ? called_at : cycle_time);
}

/* The time to give widget_schedule for a widget just updated: the cycle time for the plain ones, now for a
 * widget on the wall clock (its stamp may be later than the cycle time). */
static uint64_t schedule_time(const widget_t *widget, uint64_t cycle_time)
{
    return widget_schedule_is_aligned(widget) ? (uint64_t)(esp_timer_get_time() / 1000) : cycle_time;
}

static void show_nodata_or_widgets(screen_t *screen)
{
    if (screen->widget_display_list == NULL)
        return;                                 /* an empty layout is "ready", not "no data" */

    bool any_ok = false, any_unknown = false;
    for (widget_node_t *node = screen->widget_display_list; node != NULL; node = node->next)
    {
        data_state_t st = (node->widget->type < WIDGET_COUNT) ? s_data_state[node->widget->type] : DATA_UNKNOWN;
        any_ok |= (st == DATA_OK);
        any_unknown |= (st == DATA_UNKNOWN);
    }

    ui_system_kind_t shown = ui_system_screen_shown();
    if (any_ok || any_unknown)
    {
        /* Data again: the widgets replace the "No data" screen */
        if (shown == UI_SYS_NODATA)
        {
            ESP_LOGI("UPDATE MANAGER", "a widget has data again: the widgets come back");
            notify_screen_manager(SCREEN_ACTION_SHOW, screen->id);
        }
        return;
    }

    if (shown == UI_SYS_NODATA)
        return;                                 /* already on the display: a screen is called once */
    if (shown != UI_SYS_NONE && shown != UI_SYS_READY)
        return;                                 /* another system screen owns the display (battery, reset...) */

    char last[TIME_FORMAT_BUF] = "";
    if (s_last_ok_valid)    /* shown to the user: in his format (the API and the files keep HH:MM, widget_schedule_format_time) */
        time_format_hm(last, sizeof(last), s_last_ok_minutes / 60, s_last_ok_minutes % 60, time_format_current());
    ESP_LOGW("UPDATE MANAGER", "no widget of screen %u has data: \"No data\" screen (last update: %s)",
            (unsigned)screen->id, last[0] ? last : "none");
    draw_screen_nodata(last);
}

static void do_update(widget_t *widget, bool *wifi_required_for_update, uint64_t cycle_time)
{
    if (widget->flag & WIFI_REQUIRED)
    {
        *wifi_required_for_update = true;
        widget->update_data_timestamp = (uint32_t)cycle_time;   /* its update comes after the Wi-Fi wait */
    }
    else
    {
        update_and_stamp(widget, cycle_time);
    }
}

/* Is the Wi-Fi up? The power manager's own record of what it started and stopped (and of the boot), not a question to
 * the driver: it does not depend on what esp_wifi_get_mode() says after esp_wifi_deinit(), which was not checked on the
 * board. */
static bool wifi_driver_up(void)
{
    return power_manager_wifi_is_up();
}

static void do_wifi_update(uint64_t current_time, uint32_t *next_update_delay, bool *wifi_required_for_update)
{
    widget_node_t *current = NULL;

    /* The Wi-Fi is started at a wake-up from the bit of the cycle before, which is about the next widget update, not
     * about a change of screen: a screen switch (screen scheduler) to a screen whose widget needs the network and has
     * no data yet finds the Wi-Fi off. Start it here, or the wait below would end on nothing and the widget would be
     * called failed (journal 2026-12-07 18:01, "No data" five minutes after a boot). */
    if (wifi_cycle_plan(true, wifi_driver_up()) == WIFI_CYCLE_START_AND_WAIT)
    {
        ESP_LOGW("UPDATE MANAGER", "a widget of screen %u needs the network and the Wi-Fi is off: starting it",
                (unsigned)get_active_screen()->id);
        power_manager_start_wifi_now();
    }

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
                update_and_stamp(widget, current_time);
            }
            current = current->next;
        }
    }
    else if (wifi_cycle_attempt(wifi_driver_up(), false) == WIFI_ATTEMPT_FAILED)
    {
        /* The Wi-Fi was up and the link did not come: the widgets that need it have no data (the "No data" screen,
         * below). Not reached without an attempt (driver down): that says nothing about their data. */
        for (current = get_active_screen()->widget_display_list; current != NULL; current = current->next)
        {
            if ((current->widget->flag & WIFI_REQUIRED) && widget_schedule_is_in_window(current->widget))
                note_update_result(current->widget, ESP_FAIL);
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
