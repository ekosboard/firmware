#include "core/lv_obj_tree.h"
#include "UI.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/projdefs.h"
#include "main.h"
#include "screen_manager.h"
#include "widget.h"
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

static const char *TAG = "main display_task";


/* Registers a new widget in the widget display list */
/* @Parameters: */
/*     - Pointer to the widget_update_t structure containing the widget information to be registered. */
/* @Return: */
    /* - ESP_OK if the widget was successfully registered*/
    /* - ESP_FAIL in all other cases */
static esp_err_t register_widget(const widget_update_t *widget_update)
{
    ESP_LOGI(TAG, "register widget: %s", get_widget_type_to_string(widget_update->type));
    widget_t *new_widget = NULL;

    if (check_widget_exists_in_any_display_list(widget_update->type) == true)
        return ESP_FAIL;

    if (get_widget_by_type(widget_update->type, &new_widget) != ESP_OK)
        return ESP_FAIL;

    if (update_widget_info(widget_update) != ESP_OK)
        return ESP_FAIL;

    /* A widget that is drawn again starts from its draw function (calendar: "Loading...", no events): ask the
     * update manager for its data at its next cycle instead of after update_data_interval_ms. */
    new_widget->update_data_timestamp = 0;

    screen_t *screen = &get_main_display()->screen[widget_update->screen_id];
    widget_node_t *new_node = create_widget_display_list_node(screen->widget_display_list, new_widget);
    if (new_node == NULL)
        return ESP_FAIL;

    screen->widget_display_list = new_node;
    update_widget_display_list_json(screen->widget_display_list, screen->id);
    if (lvgl_lock(-1))
    {
        new_node->widget->draw_function(screen->lv_screen);
        lvgl_unlock();
    }

    return ESP_OK;
}

/* Updates an already registered widget with new information */
/* @Parameters: */
/*     - Pointer to the widget_update_t structure containing the updated widget information. */
/* @Return: */
/*     - ESP_OK if the widget was successfully updated and redrawn. */
/*     - ESP_FAIL if the widget node is not found, or if any update or retrieval operation fails. */
static esp_err_t update_registered_widget(const widget_update_t *widget_update)
{
    if (check_widget_exists_in_display_list(widget_update->type, widget_update->screen_id) == false)
        return ESP_FAIL;

    if (update_widget_info(widget_update) != ESP_OK)
        return ESP_FAIL;

    widget_t *widget = NULL;
    if (get_widget_by_type(widget_update->type, &widget) != ESP_OK)
        return ESP_FAIL;

    if (lvgl_lock(-1))
    {
        /* Never drawn (its screen was not shown since boot): no LVGL object yet, the new geometry is used by the draw. */
        if (widget->lv_obj != NULL)
            widget->update_function();
        lvgl_unlock();
    }
    return ESP_OK;
}

/* Unregisters a widget from the widget display list */
/* @Parameters: */
/*     -  type enum representing the ID of the widget to be unregistered. */
/* @Return: */
    /* - ESP_OK if the widget was successfully unregistered */
    /* - ESP_FAIL in all other cases */
static esp_err_t unregister_widget(const widget_type_t widget_type, const uint8_t screen_id)
{
    screen_t *screen = &get_main_display()->screen[screen_id];
    widget_node_t *current = screen->widget_display_list;
    widget_node_t *previous = NULL;

    while (current != NULL)
    {
        if (current->widget->type == widget_type) 
        {
            if (previous == NULL) 
            {
                screen->widget_display_list = current->next;
            }
            else 
            {
                previous->next = current->next;
            }

            if (lvgl_lock(-1))
            {
                /* Same guard as lvgl_clear_screen(): a widget never drawn has no LVGL object to delete. */
                if (current->widget->lv_obj != NULL)
                    current->widget->erase_function();
                lvgl_unlock();
            }
            free(current);
            update_widget_display_list_json(screen->widget_display_list, screen->id);
            return ESP_OK;
        }
        previous = current;
        current = current->next;
    }

    return ESP_FAIL;
}


/* How long the queue must stay empty before a batch of updates counts as finished. A PUT pushes its widgets
 * within a few milliseconds, the next request comes much later. */
#define BATCH_QUIET_MS  300

/* Widgets are drawn into the LVGL screen of their own screen. When another LVGL screen is loaded, the setup
 * one ("Wi-Fi connected" after the wizard) or the "No Wi-Fi" one, nothing of it reaches the e-paper: it was
 * only drawn when the board went back to IDLE (fw#70). Called when a batch is over: if the active screen
 * changed and is not the one on the display, load it and refresh in full. Nothing is done when it is already
 * on the display (LVGL has refreshed the areas that changed) or when a reset confirmation owns the display. */
static void show_active_screen_if_hidden(void)
{
    if (ui_modal_active())
        return;

    screen_t *screen = get_active_screen();
    if (lvgl_screen_is_loaded(screen))
        return;

    ESP_LOGI(TAG, "screen %u changed while another screen is on the display: showing it", (unsigned)screen->id);
    notify_screen_manager(SCREEN_ACTION_SHOW, screen->id);
}

/* Data of a widget that waits for them (update_data_timestamp 0: its settings changed, or it was just drawn) are
 * fetched at once instead of at the end of the config session. The update manager does not run in the config
 * state (it runs when the session ends), and a session lasts up to an hour: the calendar showed "Loading..." all
 * that time. The request is made by a task of its own: an HTTPS request needs more stack than this task has
 * (the update manager task, which makes the same requests, has 8 KB), and it must not hold up the queue. */
#define DATA_REFRESH_STACK  (4096 * 2)

typedef struct {
    widget_t   *widgets[WIDGET_COUNT];
    bool        redraw_only[WIDGET_COUNT];  /* no data to fetch: the widget draws again what it holds in memory */
    uint8_t     count;
    bool        all_due;        /* the config screen was dismissed: wait for the link and the time before the requests */
} data_refresh_job_t;

/* How long a refresh started by widget_manager_refresh_data() waits for the station and the SNTP time. */
#define DATA_REFRESH_LINK_WAIT_MS  20000

static void refresh_widget_data_ex(bool all_due, bool time_of_day, bool from_memory);

static volatile bool s_data_refresh_running = false;
/* The app gave the board the time while a refresh was running (widget_manager_clock_changed()): redo the "time of day" refresh
 * when that one ends, the widgets it left on "--:--" show the time then. */
static atomic_bool s_clock_redo = false;

static void data_refresh_task(void *arg)
{
    data_refresh_job_t *job = (data_refresh_job_t *)arg;

    for (uint8_t i = 0; i < job->count; i++)
    {
        widget_t *widget = job->widgets[i];

        if (job->redraw_only[i])
        {
            /* The time format changed: the hours of a calendar or of a weather panel are written again from what the widget
             * holds, no network and no wait. Its update function is the one a PUT of the layout calls. */
            if (lvgl_lock(-1))
            {
                if (widget_is_drawn(widget) && widget->update_function != NULL)
                    widget->update_function();
                lvgl_unlock();
            }
            continue;
        }

        /* A widget that needs the network waits for it: the board may just have booted (post-OTA window), and the
         * time arrives a few seconds after the address. A widget on the wall clock needs the time too. One that needs neither (sensors) goes on at once. */
        const bool needs_time = (widget->flag & WIFI_REQUIRED) || widget_schedule_is_aligned(widget);
        if (job->all_due && needs_time)
        {
            uint32_t waited = 0;
            while (waited < DATA_REFRESH_LINK_WAIT_MS &&
                    !((xEventGroupGetBits(s_wifi_event_group) & WIFI_STA_CONNECTED_BIT) && widget_schedule_time_is_synced()))
            {
                vTaskDelay(pdMS_TO_TICKS(250));
                waited += 250;
            }
            if (!(xEventGroupGetBits(s_wifi_event_group) & WIFI_STA_CONNECTED_BIT) || !widget_schedule_time_is_synced())
            {
                ESP_LOGW(TAG, "%s: no network or no time, left to the update manager", get_widget_type_to_string(widget->type));
                continue;
            }
        }

        /* Same rule as the update manager: the request is made with the LVGL lock held, so the two never run
         * the update function of a widget at the same time. */
        if (!lvgl_lock(-1))
            continue;

        /* The widget may have been erased since the job was built (a later PUT of the layout). Draw and erase run
         * under this lock too, so what is seen here stays true until the unlock. The update functions of
         * day_weather, simple_date and stock_chart do not check their child (NULL after an erase, or before the
         * first draw): widget_run_update_data() does not call them for a widget that is not drawn. */
        if (!widget_is_drawn(widget))
        {
            lvgl_unlock();
            continue;
        }

        esp_err_t err = widget_run_update_data(widget);
        lvgl_unlock();

        if (err == ESP_OK)
            widget->update_data_timestamp = (uint32_t)(esp_timer_get_time() / 1000);
        else
            ESP_LOGW(TAG, "%s: data not fetched now (%s), the update manager tries again when the session ends",
                    get_widget_type_to_string(widget->type), esp_err_to_name(err));
    }

    free(job);
    s_data_refresh_running = false;
    if (atomic_exchange(&s_clock_redo, false))
        refresh_widget_data_ex(false, true, false);
    vTaskDelete(NULL);
}

/* all_due false (a PUT of the layout): the widgets that wait for their first data and need the network, if the
 * station is on the network and the time is valid. all_due true (the config screen was dismissed, or the post-OTA
 * window starts): every widget of the active screen that has no data yet or whose interval has run out, the network
 * ones too, the task waits for the link and the time. Config state only (the HTTP server runs). */
static void refresh_widget_data_ex(bool all_due, bool time_of_day, bool from_memory);

static void refresh_widget_data(bool all_due)
{
    refresh_widget_data_ex(all_due, false, false);
}

/* The widgets that write a time of day from data they keep in memory between two updates (their data come from the network,
 * so the "time of day" refresh leaves them alone): when only the way of writing it changes, they draw it again from memory. */
static bool shows_time_from_memory(const widget_t *widget)
{
    static const char *const types[] = { "google_calendar", "apple_calendar", "meteo", "openweathermap" };
    const char *name = get_widget_type_to_string(widget->type);

    for (unsigned i = 0; i < sizeof(types) / sizeof(types[0]); i++)
        if (name != NULL && strcmp(name, types[i]) == 0)
            return true;
    return false;
}

/* time_of_day (the timezone changed): the widgets that show the time of day are asked for a redraw whatever their
 * interval says: the ones on the wall clock (the clock) and those that need no network (cheap, local). The
 * network ones show their server's data, and are left to their next update, except with from_memory (the time format
 * changed): the calendars and the weather panels then draw their hours again from what they hold. */
static void refresh_widget_data_ex(bool all_due, bool time_of_day, bool from_memory)
{
    if (get_server_handler() == NULL || s_data_refresh_running)
        return;
    if (time_of_day && !widget_schedule_time_is_synced())
        return;     /* no time yet, nothing to show in another zone (the widgets say "no data") */
    if (!all_due && !time_of_day &&
            ((xEventGroupGetBits(s_wifi_event_group) & WIFI_STA_CONNECTED_BIT) == 0 || !widget_schedule_time_is_synced()))
        return;

    data_refresh_job_t *job = calloc(1, sizeof(*job));
    if (job == NULL)
        return;
    job->all_due = all_due;

    const uint64_t now_ms = esp_timer_get_time() / 1000;
    for (widget_node_t *node = get_active_screen()->widget_display_list; node != NULL; node = node->next)
    {
        widget_t *widget = node->widget;
        if (widget->lv_obj == NULL || widget->update_data_function == NULL || job->count >= WIDGET_COUNT ||
                !widget_schedule_is_in_window(widget))
            continue;

        bool wanted;
        bool redraw_only = false;
        if (time_of_day)
        {
            wanted = widget_schedule_is_aligned(widget) || !(widget->flag & WIFI_REQUIRED);
            if (!wanted && from_memory && shows_time_from_memory(widget))
                wanted = redraw_only = true;
        }
        else if (all_due)
            wanted = (widget->update_data_timestamp == 0) || widget_schedule_interval_expired(widget, now_ms);
        else
            wanted = (widget->update_data_timestamp == 0) && (widget->flag & WIFI_REQUIRED);
        if (wanted)
        {
            job->redraw_only[job->count] = redraw_only;
            job->widgets[job->count++] = widget;
        }
    }

    s_data_refresh_running = (job->count > 0);
    if (job->count == 0 || xTaskCreate(data_refresh_task, "data_refresh", DATA_REFRESH_STACK, job, 2, NULL) != pdPASS)
    {
        s_data_refresh_running = false;
        free(job);
    }
}

static void refresh_widget_data_now(void)
{
    refresh_widget_data(false);
}

void widget_manager_refresh_data(void)
{
    refresh_widget_data(true);
}

void widget_manager_timezone_changed(void)
{
    /* all_due false: no wait for the link (the user is talking to the board, the time is what it is); the clock
     * shows "no data" when the time was never set. If another refresh is running, this one is skipped: the update
     * manager redoes the cycle when the session ends and the next boundary is computed in the new zone anyway. */
    refresh_widget_data_ex(false, true, false);
}

void widget_manager_clock_changed(void)
{
    /* The time came from the app (POST /api/system/config/time): the clock, the date and the other widgets that write the time
     * of day leave "--:--", in a refresh of their own like the timezone's. Unlike the timezone, the refresh that is running
     * may be the one that waits (up to 20 s per widget) for a time and a network that a board in setup mode never gets: the
     * request is kept and done when it ends. A job that ends between the test and the store takes the request itself. */
    if (s_data_refresh_running)
    {
        atomic_store(&s_clock_redo, true);
        if (s_data_refresh_running)
            return;
        if (!atomic_exchange(&s_clock_redo, false))
            return;     /* the job that just ended took it */
    }
    refresh_widget_data_ex(false, true, false);
}

void widget_manager_time_format_changed(void)
{
    /* Same job as for the timezone, plus the widgets that keep their data in memory. If another refresh is running this one is
     * skipped: the widgets of that refresh read the format when they draw, and a calendar draws again at its next resize. */
    refresh_widget_data_ex(false, true, true);
}

/* Manages widget registration and updates based on the widget update queue */
/* @Parameters: */
/*     - pvParameters: Pointer to the task handle for the display task, passed in during task creation. */
/* @Behavior: */
/*     - Repeatedly checks the widget update queue for any new updates. */
/*     - Registers or unregisters widgets based on their active state in the widget_update structure. */
/*     - Notifies the display task of updates to trigger UI refreshes. */
/* @Return: */
/*     - None */
void widget_manager_task(void *pvParameters)
{
    widget_update_t widget_update;
    esp_err_t err;
    bool active_screen_changed = false;     /* since the last time the queue was empty for BATCH_QUIET_MS */

    while (42)
    {
        err = pop_widget_update_queue_wait(&widget_update, active_screen_changed ? BATCH_QUIET_MS : portMAX_DELAY);
        if (err == ESP_OK)
        {
            ESP_LOGI(TAG, "widget manager task get update from queue: %s", get_widget_type_to_string(widget_update.type));
            if (widget_update.action == WIDGET_ACTION_DRAW)
            {
                err = register_widget(&widget_update);
                if (err != ESP_OK)
                    continue;
            }
            else if (widget_update.action == WIDGET_ACTION_UPDATE)
            {
                err = update_registered_widget(&widget_update);
                if (err != ESP_OK)
                    continue;
            }
            else if (widget_update.action == WIDGET_ACTION_ERASE)
            {
                err = unregister_widget(widget_update.type, widget_update.screen_id);
                if (err != ESP_OK)
                    continue;
            }

            if (widget_update.screen_id == get_main_display()->active_screen)
                active_screen_changed = true;
        }
        else if (err == ESP_ERR_TIMEOUT && active_screen_changed)
        {
            active_screen_changed = false;
            show_active_screen_if_hidden();
            refresh_widget_data_now();
        }
        if (err == ESP_OK)      /* the stack is 4096 bytes: this line shows how close a draw came to it (fw#84: a week draw overflowed it) */
            ESP_LOGI(TAG, "stack: %u of 4096 bytes never used so far", (unsigned)uxTaskGetStackHighWaterMark(NULL));
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
