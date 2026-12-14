#include "input_chord.h"
#include "EPD.h"
#include "UI.h"
#include "board_reset.h"
#include "chord_core.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "ota_context.h"
#include "screen_manager.h"

static const char *TAG = "CHORD";

#define CHORD_POLL_MS       50
/* How long the UI task waits for the e-paper to be usable (restore after a wake-up: about 8 s) */
#define DISPLAY_READY_WAIT_MS   30000

typedef enum { CMD_SHOW, CMD_CANCEL, CMD_RUN } chord_cmd_kind_t;

typedef struct {
    chord_cmd_kind_t    kind;
    chord_level_t       level;
    const char          *why;
} chord_cmd_t;

static chord_core_t s_core;
static SemaphoreHandle_t s_lock;        /* protects s_core: the sampling task and the UI task both use it */
static QueueHandle_t s_queue;
static int s_pending_cmds;              /* queued or being handled by the UI task; atomic: two tasks change it */

static inline uint32_t now_ms(void)
{
    return esp_log_timestamp();         /* same clock as the input task */
}

static const char *level_name(chord_level_t level)
{
    return level == CHORD_LEVEL_FACTORY ? "FACTORY" : "NETWORK";
}

static bool ota_running(void)
{
    bool in_progress = false;
    ota_context_get_status(NULL, NULL, &in_progress);
    return in_progress;
}

static void post(chord_cmd_kind_t kind, chord_level_t level, const char *why)
{
    chord_cmd_t cmd = { .kind = kind, .level = level, .why = why };
    __atomic_fetch_add(&s_pending_cmds, 1, __ATOMIC_SEQ_CST);
    if (xQueueSend(s_queue, &cmd, 0) != pdTRUE)
    {
        __atomic_fetch_sub(&s_pending_cmds, 1, __ATOMIC_SEQ_CST);
        ESP_LOGE(TAG, "command queue full: dropped");
    }
}

/* ------------------------------------------------------------------------------------------------------------
 * Sampling task
 * ---------------------------------------------------------------------------------------------------------- */

static void handle_event(chord_event_t ev, chord_level_t level)
{
    switch (ev)
    {
        case CHORD_EV_SHOW:
            ESP_LOGW(TAG, "both buttons held for %s: %s reset asked, confirmation screen requested",
                    level == CHORD_LEVEL_FACTORY ? "15 s" : "5 s", level_name(level));
            post(CMD_SHOW, level, NULL);
            break;
        case CHORD_EV_REFUSED:
            ESP_LOGW(TAG, "both buttons held for 5 s, but an OTA update is running: gesture refused");
            break;
        case CHORD_EV_CONFIRM:
            ESP_LOGW(TAG, "short press on the top button: %s reset CONFIRMED", level_name(level));
            post(CMD_RUN, level, NULL);
            break;
        case CHORD_EV_CANCEL_OTHER:
            ESP_LOGW(TAG, "short press on the other button: %s reset cancelled", level_name(level));
            post(CMD_CANCEL, level, "other button");
            break;
        case CHORD_EV_CANCEL_LONG:
            ESP_LOGW(TAG, "press that was not short: %s reset cancelled", level_name(level));
            post(CMD_CANCEL, level, "long press");
            break;
        case CHORD_EV_CANCEL_BOTH:
            ESP_LOGW(TAG, "both buttons pressed again: %s reset cancelled", level_name(level));
            post(CMD_CANCEL, level, "both buttons again");
            break;
        case CHORD_EV_CANCEL_TIMEOUT:
            ESP_LOGW(TAG, "no press within %d s: %s reset cancelled", CHORD_CONFIRM_MS / 1000, level_name(level));
            post(CMD_CANCEL, level, "timeout");
            break;
        case CHORD_EV_CANCEL_NO_SCREEN:
            ESP_LOGW(TAG, "the confirmation screen never came up: %s reset cancelled", level_name(level));
            post(CMD_CANCEL, level, "no screen");
            break;
        default:
            break;
    }
}

static void chord_task(void *arg)
{
    TickType_t last_wake = xTaskGetTickCount();

    for (;;)
    {
        const bool sw1 = gpio_get_level(SWITCH_1_GPIO) == 0;
        const bool sw2 = gpio_get_level(SWITCH_2_GPIO) == 0;
        /* An update must never be cut by a gesture. Read at every sample, whatever the buttons do: it used to be
         * read only while both were down, and one bouncing sample was enough to let the gesture through. */
        const bool allowed = !ota_running();

        xSemaphoreTake(s_lock, portMAX_DELAY);
        chord_event_t ev = chord_core_step(&s_core, now_ms(), sw1, sw2, allowed);
        chord_level_t level = s_core.level;
        xSemaphoreGive(s_lock);

        if (ev != CHORD_EV_NONE)
            handle_event(ev, level);

        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(CHORD_POLL_MS));
    }
}

/* ------------------------------------------------------------------------------------------------------------
 * UI task: confirmation screens, redraw on cancel, the reset itself
 * ---------------------------------------------------------------------------------------------------------- */

static bool wait_display_ready(uint32_t timeout_ms)
{
    for (uint32_t waited = 0; waited < timeout_ms; waited += 100)
    {
        if (ui_display_ready())
            return true;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    return ui_display_ready();
}

/* Draws the screen of the active widgets again, as CONFIG_EXIT does (a draw, then a forced refresh). */
static void redraw_active_screen(void)
{
    display_t *display = get_main_display();

    xEventGroupClearBits(get_epd_event_group(), EPD_EVENT_FLUSH_COMPLETE);
    notify_screen_manager(SCREEN_ACTION_DRAW_ONLY, display->active_screen);
    epd_wait_flush_complete(pdMS_TO_TICKS(5000));

    xEventGroupClearBits(get_epd_event_group(), EPD_EVENT_FLUSH_COMPLETE);
    notify_screen_manager(SCREEN_ACTION_FORCE_REFRESH, display->active_screen);
    epd_wait_flush_complete(pdMS_TO_TICKS(12000));
}

static void ui_show(chord_level_t level)
{
    if (!wait_display_ready(DISPLAY_READY_WAIT_MS))
    {
        ESP_LOGE(TAG, "the e-paper is not usable: no confirmation screen (the request times out by itself)");
        return;
    }

    ui_modal_begin();
    ESP_LOGI(TAG, "drawing the %s confirmation screen", level_name(level));
    draw_screen_reset_confirm(level == CHORD_LEVEL_FACTORY ? UI_RESET_FACTORY : UI_RESET_NETWORK);
    epd_wait_flush_complete(pdMS_TO_TICKS(10000));

    xSemaphoreTake(s_lock, portMAX_DELAY);
    chord_core_screen_shown(&s_core, level);
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "%s confirmation screen is on the display", level_name(level));
}

static void ui_cancel(const char *why)
{
    if (!ui_modal_active())
    {
        ESP_LOGI(TAG, "cancelled (%s): no confirmation screen was up", why != NULL ? why : "?");
        return;
    }

    ESP_LOGI(TAG, "cancelled (%s): drawing the previous screen again", why != NULL ? why : "?");
    if (ui_modal_end())
        epd_wait_flush_complete(pdMS_TO_TICKS(10000));      /* a system screen, loaded again by ui_modal_end() */
    else
        redraw_active_screen();                             /* a widget screen */
    ESP_LOGI(TAG, "previous screen is back");
}

static void ui_run(chord_level_t level)
{
    if (ota_running())
    {
        ESP_LOGW(TAG, "an OTA update started in the meantime: the reset is refused");
        ui_cancel("OTA running");
        return;
    }

    /* The gate: from here on the reset is finished by the next boot whatever happens. If it cannot be written
     * nothing has changed and the board goes on as it was. */
    if (board_reset_gate(level == CHORD_LEVEL_FACTORY ? BOARD_RESET_FACTORY : BOARD_RESET_NETWORK) != ESP_OK)
    {
        ui_cancel("the gate could not be written");
        return;
    }

    ESP_LOGW(TAG, "%s reset: showing the restart screen, then restarting", level_name(level));
    draw_screen_reset_confirm(UI_RESET_RESTARTING);
    epd_wait_flush_complete(pdMS_TO_TICKS(10000));

    board_reset_restart();      /* does not return */
}

static void ui_task(void *arg)
{
    chord_cmd_t cmd;

    for (;;)
    {
        if (xQueueReceive(s_queue, &cmd, portMAX_DELAY) != pdTRUE)
            continue;

        switch (cmd.kind)
        {
            case CMD_SHOW:      ui_show(cmd.level); break;
            case CMD_CANCEL:    ui_cancel(cmd.why); break;
            case CMD_RUN:       ui_run(cmd.level); break;
        }
        __atomic_fetch_sub(&s_pending_cmds, 1, __ATOMIC_SEQ_CST);
    }
}

/* ------------------------------------------------------------------------------------------------------------
 * Interface
 * ---------------------------------------------------------------------------------------------------------- */

bool input_chord_swallow(const input_event_t *event)
{
    if (s_lock == NULL)
        return false;

    const uint32_t press_start = now_ms() - event->duration_ms;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool owned = chord_core_owns_press(&s_core, press_start);
    xSemaphoreGive(s_lock);
    return owned;
}

bool input_chord_busy(void)
{
    if (s_lock == NULL)
        return false;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool busy = chord_core_gesture_active(&s_core);
    xSemaphoreGive(s_lock);
    return busy || __atomic_load_n(&s_pending_cmds, __ATOMIC_SEQ_CST) > 0;
}

void input_chord_wait_idle(uint32_t timeout_ms)
{
    for (uint32_t waited = 0; waited < timeout_ms; waited += 100)
    {
        if (!input_chord_busy())
            return;
        if (waited == 0)
            ESP_LOGI(TAG, "a reset gesture is in progress: waiting for it to end");
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    ESP_LOGW(TAG, "a reset gesture is still in progress after %lu ms: not waiting any longer", (unsigned long)timeout_ms);
}

void input_chord_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    s_queue = xQueueCreate(8, sizeof(chord_cmd_t));
    if (s_lock == NULL || s_queue == NULL)
    {
        ESP_LOGE(TAG, "no memory: the reset gesture is not available");
        s_lock = NULL;
        return;
    }

    /* A start (power-on or reset) is DISARMED until both buttons were seen released; a wake-up from light sleep
     * does not come through here, so it keeps the state it had. */
    chord_core_init(&s_core, now_ms());
    ESP_LOGI(TAG, "reset gesture ready (reset reason %d): both buttons held %d s = network reset, %d s = factory reset, "
            "confirm with a short press on the top button (GPIO%d)",
            (int)esp_reset_reason(), CHORD_NETWORK_MS / 1000, CHORD_FACTORY_MS / 1000,
            CHORD_CONFIRM_SWITCH == 2 ? (int)SWITCH_2_GPIO : (int)SWITCH_1_GPIO);

    /* Above the managers (3) so that the sampling is not late, below LVGL (10) */
    xTaskCreate(chord_task, "chord", 3072, NULL, 5, NULL);
    xTaskCreate(ui_task, "reset_ui", 6144, NULL, 4, NULL);
}
