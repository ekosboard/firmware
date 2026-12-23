#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "screen_manager.h"
#include "screen_requests.h"
#include "UI.h"
#include <stdint.h>

/* The requests waiting for the task (screen_requests.h). Every access holds s_lock, a few instructions at a time; the
 * logging is done outside it. A task notification only wakes the task up. */
static screen_requests_t s_requests;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

/* Task to manage screen updates and actions on the main display */
/* The screen_manager_task serves requests made with notify_screen_manager(): a screen ID and an */
/* action, performed in the order the requests were made (screen_requests.h: a FIFO, not a single */
/* notification value that the next request would overwrite). It performs actions like clearing, */
/* drawing, or switching screens. This task allows external components to trigger screen changes, */
/* enabling flexibility for API calls, GPIO inputs, or other triggers. */
/* @Requests: */
/*     - Screen ID: the screen to be updated. */
/*     - Action flag: defining the action to perform, such as clear, draw, or switch actions. */
/* @Actions: */
/*     - SCREEN_ACTION_CLEAR_ONLY: Clear the current screen without affecting the driver buffer. */
/*     - SCREEN_ACTION_CLEAR_WITH_DRIVER: Clear both the screen and the driver buffer. */
/*     - SCREEN_ACTION_DRAW_ONLY: Draw the screen without clearing the driver buffer. */
/*     - SCREEN_ACTION_DRAW_WITH_DRIVER: Draw the screen and clear the driver buffer. */
/*     - SCREEN_ACTION_SWITCH_ONLY: Switch to a different screen without clearing. */
/*     - SCREEN_ACTION_SWITCH_AND_CLEAR: Switch to a different screen and clear the driver buffer. */
/*     - SCREEN_ACTION_FORCE_REFRESH: Full refresh of the screen that is loaded in LVGL. */
/*     - SCREEN_ACTION_SHOW: Load the screen if another one is on the display (a system screen such as the */
/*       setup one), then a full refresh. */
/* One request. A FORCE_REFRESH or a SHOW is about "the screen that is active": the id the sender gave is the active
 * screen of the moment it asked, and a request served before this one may have switched to another (a press asked for
 * the next screen, then the update manager asked for a full refresh of the screen that was active). Such a request must
 * not bring the old screen back: it works on the screen that is active now. */
static void handle_request(display_t *display, uint8_t action, uint8_t screen_id)
{
    if (action == SCREEN_ACTION_FORCE_REFRESH || action == SCREEN_ACTION_SHOW)
    {
        if (screen_id != display->active_screen)
            ESP_LOGW("SCREEN_MANAGER_TASK", "request %u was for screen %u, the active screen is %u: used",
                    (unsigned)action, (unsigned)screen_id, (unsigned)display->active_screen);
        screen_id = display->active_screen;
    }

    if (set_active_screen(screen_id) != ESP_OK)
    {
        ESP_LOGE("SCREEN_MANAGER_TASK", "Set active screen failed");
        return;
    }

    ESP_LOGI("SCREEN_MANAGER_TASK", "Screen id: %d", screen_id);
    screen_t *screen = get_active_screen();

    switch (action)
    {
        case SCREEN_ACTION_CLEAR_ONLY:
            lvgl_clear_screen(screen, NULL);
            break;

        case SCREEN_ACTION_CLEAR_WITH_DRIVER:
            lvgl_clear_screen(screen, display->display_driver->clear);
            break;

        case SCREEN_ACTION_DRAW_ONLY:
            lvgl_draw_screen(screen, NULL);
            break;

        case SCREEN_ACTION_DRAW_WITH_DRIVER:
            lvgl_draw_screen(screen, display->display_driver->clear);
            break;

        case SCREEN_ACTION_SWITCH_ONLY:
            lvgl_switch_screen(screen, NULL);
            break;

        case SCREEN_ACTION_SWITCH_AND_CLEAR:
            lvgl_switch_screen(screen, display->display_driver->clear);
            break;

        case SCREEN_ACTION_FORCE_REFRESH:
            lvgl_force_refresh_screen(screen, display->display_driver->clear);
            /* lvgl_force_refresh_screen(screen, NULL); */
            break;

        case SCREEN_ACTION_SHOW:
            lvgl_show_screen(screen, display->display_driver->clear);
            break;

        default:
            // SCREEN_ACTION_NONE
            break;
    }
}

void screen_manager_task(void *pvParameters)
{
    display_t *display = get_main_display();

    while (42)
    {
        screen_request_t req;
        bool got;

        /* everything that waits, in order, then sleep until the next request */
        for (;;)
        {
            portENTER_CRITICAL(&s_lock);
            got = screen_requests_pop(&s_requests, &req);
            portEXIT_CRITICAL(&s_lock);
            if (!got)
                break;

            handle_request(display, req.action, req.screen_id);

            portENTER_CRITICAL(&s_lock);
            screen_requests_done(&s_requests);
            portEXIT_CRITICAL(&s_lock);
        }

        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
}

/* Asks the screen manager task to perform an action on a screen */
/* @Parameters: */
/*     - action: The action to perform, encoded as a uint8_t. */
/*     - screen_id: The ID of the screen to act on, encoded as a uint8_t. */
/* @Behavior: */
/*     - Adds the request at the end of the queue of the task (screen_requests.h) and wakes the task up. Returns at */
/*       once, whatever the task is doing: the request is served after those that were made before it. */
/*     - Dropped (logged) while a reset confirmation owns the display; dropped without a log when the task does */
/*       not exist yet (no screen is configured). */
/* @Return: */
/*     - None */
void notify_screen_manager(uint8_t action, uint8_t screen_id)
{
    /* A reset confirmation owns the display (ui_modal_begin): nothing replaces it. The screen that was there is
     * drawn again when it ends, whatever was asked in between. */
    if (ui_modal_active())
    {
        ESP_LOGW("SCREEN_MANAGER_TASK", "request %u for screen %u dropped: a reset confirmation is on the display",
                (unsigned)action, (unsigned)screen_id);
        return;
    }

    TaskHandle_t screen_manager_task_handle = xTaskGetHandle("screen_manager_task");
    if (screen_manager_task_handle == NULL)
        return;

    screen_request_t req = { .action = action, .screen_id = screen_id };
    screen_request_t dropped = { 0, 0 };
    uint8_t waiting;
    bool busy;

    portENTER_CRITICAL(&s_lock);
    busy = s_requests.busy;
    screen_request_result_t result = screen_requests_push(&s_requests, req, &dropped);
    waiting = screen_requests_waiting(&s_requests);
    portEXIT_CRITICAL(&s_lock);

    if (result == SCREEN_REQUEST_DROPPED_OLDEST)
        ESP_LOGW("SCREEN_MANAGER_TASK", "queue full (%u): request %u for screen %u dropped, the oldest one",
                (unsigned)SCREEN_REQUESTS_MAX, (unsigned)dropped.action, (unsigned)dropped.screen_id);
    else if (result == SCREEN_REQUEST_MERGED)
        ESP_LOGI("SCREEN_MANAGER_TASK", "request %u for screen %u is already waiting", (unsigned)action, (unsigned)screen_id);
    else if (busy || waiting > 1)
        ESP_LOGI("SCREEN_MANAGER_TASK", "request %u for screen %u queued (%u waiting, task %s)", (unsigned)action,
                (unsigned)screen_id, (unsigned)waiting, busy ? "busy" : "about to run");

    xTaskNotifyGive(screen_manager_task_handle);
}

bool screen_manager_is_idle(void)
{
    bool idle;

    portENTER_CRITICAL(&s_lock);
    idle = screen_requests_idle(&s_requests);
    portEXIT_CRITICAL(&s_lock);
    return idle;
}

/* Waits (bounded) until the task has served every request made so far: nothing waits and nothing is being served.
 * For the update manager: the widgets it updates must have been drawn by the draw that was asked before it. */
bool screen_manager_wait_idle(uint32_t timeout_ms)
{
    for (uint32_t waited = 0; ; waited += 50)
    {
        bool idle;

        portENTER_CRITICAL(&s_lock);
        idle = screen_requests_idle(&s_requests);
        portEXIT_CRITICAL(&s_lock);

        if (idle)
            return true;
        if (waited >= timeout_ms)
        {
            ESP_LOGW("SCREEN_MANAGER_TASK", "still busy after %u ms: not waiting any longer", (unsigned)timeout_ms);
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}
