#include "UI.h"
#include "battery_monitor.h"
#include "battery_policy.h"
#include "clock_source.h"
#include "driver/gpio.h"
#include "esp_bit_defs.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "freertos/idf_additions.h"
#include "freertos/projdefs.h"
#include "input_chord.h"
#include "lvgl_tick.h"
#include "main.h"
#include "ota_validation.h"
#include "portmacro.h"
#include "side_bar_status.h"
#include "sleep_wake.h"
#include "soc/gpio_num.h"
#include "state_manager.h"
#include "touch_wake_power.h"
#include "touch_window_run.h"
#include "wifi.h"
#include "wifi_cycle.h"
#include <stdint.h>


/* The Wi-Fi is up and must be stopped before the next sleep. True at the boot (the init state started it). Set again
 * when the power manager starts the Wi-Fi at a wake-up, and when the update manager starts it in its cycle
 * (power_manager_start_wifi_now()): the update manager and the power manager never run at the same time (the power
 * manager waits for the notification the update manager sends at the end of its cycle), so a plain flag is enough. */
static volatile bool s_wifi_needed_to_stop = true;

bool power_manager_wifi_is_up(void)
{
    return s_wifi_needed_to_stop;
}

void power_manager_start_wifi_now(void)
{
    clean_start_wifi();
    s_wifi_needed_to_stop = true;
}

/* The GPIO wake source of the two switches is on: taken away once, whoever asks (esp_sleep_disable_wakeup_source() logs an error for a source
 * that is not on, and the touch window takes it away before the code that follows the loop does). */
static bool s_gpio_wake_on;

/* What the touch window may reach in the power manager (touch_window_run.h). Defined after the functions it points to. */
#ifdef CONFIG_EKOS_TOUCH_WAKE
static bool wake_button_low(void);
static void disable_gpio_wakeup(void);
static void stop_wifi_station(void);
static const touch_window_env_t s_window_env = {
    .button_low = wake_button_low,
    .prepare_buttons = disable_gpio_wakeup,
    .wifi_is_up = power_manager_wifi_is_up,
    .wifi_start = power_manager_start_wifi_now,
    .wifi_stop = stop_wifi_station,
};
#endif

/* The station goes down and the connection bits are cleared. The same steps before every sleep and at the end of a touch window. */
static void stop_wifi_station(void)
{
    clean_stop_wifi();
    xEventGroupClearBits(s_wifi_event_group, WIFI_STA_CONNECTED_BIT | WIFI_STA_FAIL_BIT);
    //FIXME: utiliser WIFI_EVENT_STA_STOP
    vTaskDelay(pdMS_TO_TICKS(2000));
    s_wifi_needed_to_stop = false;
}

static void enable_gpio_wakeup()
{
    gpio_config_t io_conf = {
        .pin_bit_mask = ((1ULL << GPIO_NUM_3) | (1ULL << GPIO_NUM_4)),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        /* No GPIO interrupt: gpio_config() with a level type also enables the interrupt of the pin, and a button still
         * held when the light sleep ends then fires it again and again (no handler, level still low) until the
         * interrupt watchdog resets the board. The wake-up only needs gpio_wakeup_enable() below, which sets the
         * level type and the wake-up bit of the pin (ESP-IDF light sleep example). */
        .intr_type = GPIO_INTR_DISABLE
    };
    gpio_config(&io_conf);
    gpio_wakeup_enable(GPIO_NUM_3, GPIO_INTR_LOW_LEVEL);
    gpio_wakeup_enable(GPIO_NUM_4, GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();
    s_gpio_wake_on = true;
}

static bool wake_button_low(void)
{
    return gpio_get_level(GPIO_NUM_3) == 0 || gpio_get_level(GPIO_NUM_4) == 0;
}

static void disable_gpio_wakeup()
{
    if (s_gpio_wake_on)
    {
        esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
        s_gpio_wake_on = false;
    }

    gpio_wakeup_disable(GPIO_NUM_3);
    gpio_wakeup_disable(GPIO_NUM_4);

    gpio_intr_disable(GPIO_NUM_3);
    gpio_intr_disable(GPIO_NUM_4);

    gpio_set_intr_type(GPIO_NUM_3, GPIO_INTR_DISABLE);
    gpio_set_intr_type(GPIO_NUM_4, GPIO_INTR_DISABLE);

    while (gpio_get_level(GPIO_NUM_3) == 0 || \
            gpio_get_level(GPIO_NUM_4) == 0)
    {
        /* Both buttons are held: the reset gesture (input_chord.c) counts the hold from the wake-up, and the
         * wake-up must not wait for the release, or the e-paper would not be restored (about 8 s) and the
         * confirmation screen could not come up while the user is still holding. The input task is not
         * running yet, and what it sees later of this press is dropped (input_chord_swallow). */
        if (gpio_get_level(GPIO_NUM_3) == 0 && gpio_get_level(GPIO_NUM_4) == 0)
            break;
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    gpio_config_t io_conf = {
        .pin_bit_mask = ((1ULL << GPIO_NUM_3) | (1ULL << GPIO_NUM_4)),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    gpio_config(&io_conf);
}

/**
 * @brief Manages power state and handles sleep transitions.
 * @param pvParameters Pointer to the task parameters, expected to be a TaskHandle_t* for update_manager_task.
 * @details
 * - Waits for a notification containing a wake-up time and a Wi-Fi requirement flag.
 * - Stops Wi-Fi if it was previously needed and is no longer required.
 * - Configures and enters light sleep mode.
 * - Upon wake-up:
 *   - If the wake-up was triggered by a GPIO event, posts an event to `state_manager_loop`.
 *   - If the wake-up was triggered by a timer, restarts Wi-Fi if needed and notifies `update_manager_task`.
 * @note
 * - The notification value is a bitmask:
 *   - Lower bits (`TIMER_MASK`) store the sleep duration.
 *   - The `WIFI_REQUIRED` flag indicates if Wi-Fi should be restarted after sleep.
 * - Uses `esp_sleep_enable_timer_wakeup()` and `esp_light_sleep_start()` for sleep management.
 * - Ensures wake-up reason is valid before proceeding.
 */
void power_manager_task(void *pvParameters)
{
    TaskHandle_t *setup_task_handle = (TaskHandle_t*)pvParameters;

    uint32_t wakeup_time;
    display_t *display = get_main_display();

    while (42)
    {
        if (xTaskNotifyWait(0, ULONG_MAX, &wakeup_time, portMAX_DELAY) == pdPASS)
        {
            uint32_t timer_value = wakeup_time & TIMER_MASK;
            bool wifi_needed_to_start = (wakeup_time & WIFI_REQUIRED) != 0;

            ESP_LOGI("POWER MANAGER",
                    "Get notif: %" PRIu32
                    " | wifi needed: %d",
                    timer_value,
                    wifi_needed_to_start);

            /* No sleep in the middle of a reset gesture (its confirmation screen is up and waits for a press) */
            input_chord_wait_idle(INPUT_CHORD_WAIT_MS);

            ui_display_set_ready(false);
            if (lvgl_tick_stop() != ESP_OK)
                ESP_LOGE("POWER MANAGER", "LVGL timer stop errorr");

            if (s_wifi_needed_to_stop == true)
            {
                /* How the attempt of this cycle ended, kept for the side bar before the Wi-Fi goes down: the alert
                 * says it at the next refresh (SPEC 4.2). The driver is up here, so "not connected" is a failed
                 * attempt, as the update manager takes it (wifi_cycle_attempt). A cycle without Wi-Fi leaves the
                 * last answer as it is. */
                side_bar_status_set_sync_failed(wifi_cycle_attempt(true, (xEventGroupGetBits(s_wifi_event_group) &
                        WIFI_STA_CONNECTED_BIT) != 0) == WIFI_ATTEMPT_FAILED);
                stop_wifi_station();
            }

            // Programmer le sleep
            ESP_LOGW("POWER MANAGER: ", "sleep start");
            /* Light sleep freezes the stability timer: do not leave a healthy image pending while
             * the power can go away (see ota_validation.h). */
            ota_validation_validate_now("before sleep", OTA_VALIDATION_MIN_STABLE_BEFORE_SLEEP_MS);
            uint32_t wakeup_reason;
            battery_wake_t bw;
            bool lay_down = false;      /* the board lay down on an empty cell at least once in this round */
            bool refused = false;       /* the last light sleep did not happen (fw#78) */
#ifdef CONFIG_EKOS_TOUCH_WAKE
            /* The touch wake-up (touch_wake_sleep.h): a touch on the screen, or the bound of a range, cuts the sleep short; the board looks
             * at it and goes on sleeping for the REST of the timer that was asked for, with no display, no Wi-Fi and no battery reading.
             * `tw_total_ms` and `tw_t0_us` are that timer and the moment it began (esp_timer counts the sleep, the FreeRTOS ticks do not). */
            touch_wake_sleep_t tws = { .timer_ms = timer_value };
            uint32_t tw_total_ms = timer_value;
            int64_t tw_t0_us = esp_timer_get_time();
            bool tw_resleep = false;    /* this sleep goes on with the rest of the one a touch or a bound cut short */
#endif

            for (;;)
            {
                if (refused)
                {
                    /* A refusal that repeats (a button held on the empty cell) must not become a busy loop */
                    vTaskDelay(pdMS_TO_TICKS(SLEEP_WAKE_RETRY_PAUSE_MS));
                }

#ifdef CONFIG_EKOS_TOUCH_WAKE
                if (!tw_resleep)
                {
                    tw_total_ms = timer_value;
                    tw_t0_us = esp_timer_get_time();
                }
                tw_resleep = false;
                /* The controller listens or sleeps, and the timer may end at the next bound of the ranges (up to 300 ms with a finger down) */
                touch_wake_sleep_begin(timer_value, &tws);
                esp_sleep_enable_timer_wakeup((uint64_t)tws.timer_ms * 1000ULL);
#else
                esp_sleep_enable_timer_wakeup(timer_value * 1000ULL);
#endif
                enable_gpio_wakeup();

                esp_err_t slept = esp_light_sleep_start();
#ifdef CONFIG_EKOS_TOUCH_WAKE
                const bool tw_button_low = wake_button_low();       /* first: a button is a button, whatever else woke the board */
                /* The sleep was refused because a wake source was already active: with the controller armed, INT was low at the entry (a
                 * touch that goes on pulses it 15 ms low, 15 ms high: sampling the pin afterwards would miss it half of the time) */
                const bool tw_source_active = (slept == ESP_ERR_SLEEP_REJECT);
#endif

                /* esp_light_sleep_start() refuses to sleep when a wake source is already due (a timer of 0 ms, a
                 * button low): the cause then stays "undefined", and waiting for it to change never ended (fw#78,
                 * task_wdt every 10 s, buttons dead). A refused sleep is a wake-up at once. */
                sleep_wake_t sw = sleep_wake_resolve(slept == ESP_OK, esp_sleep_get_wakeup_causes(), wake_button_low(),
                                                     BIT(ESP_SLEEP_WAKEUP_TIMER), BIT(ESP_SLEEP_WAKEUP_GPIO),
                                                     BIT(ESP_SLEEP_WAKEUP_UNDEFINED));
                wakeup_reason = sw.causes;
                refused = sw.refused;
                if (refused)
                    ESP_LOGW("POWER MANAGER", "light sleep refused (%s, timer %" PRIu32 " ms): taken as a wake-up (%s)",
                            esp_err_to_name(slept), timer_value, (wakeup_reason & BIT(ESP_SLEEP_WAKEUP_GPIO)) ? "button" : "timer");
                ESP_LOGW("POWER MANAGER", "Wakeup reason: %d", wakeup_reason);

#ifdef CONFIG_EKOS_TOUCH_WAKE
                {
                    touch_wake_pre_t tw_verdict;
                    const touch_wake_wake_t tw_kind = touch_wake_sleep_end(&tws, refused, (wakeup_reason & BIT(ESP_SLEEP_WAKEUP_TIMER)) != 0,
                                                                          (wakeup_reason & BIT(ESP_SLEEP_WAKEUP_GPIO)) != 0, tw_button_low, tw_source_active, &tw_verdict);
                    if (tw_kind != TOUCH_WAKE_WAKE_OTHER)
                    {
                        /* A touch or the bound of a range. No button is low: the wake-up is not the one of a button. */
                        bool tw_button = false;
                        if (tw_kind == TOUCH_WAKE_WAKE_TOUCH && tw_verdict == TOUCH_WAKE_PRE_ACCEPT)
                        {
                            /* A touch that passed the pre-filter opens the touch window (touch_window.h): the user can change the screen or press a
                             * widget; when it ends the display, LVGL and the Wi-Fi are down again, as before a sleep. A finger that does not leave
                             * (opened false) is no touch to act on: the switches' wake source is taken away and nothing else was done. */
                            touch_window_result_t wr;
                            touch_window_run(&s_window_env, &wr);
                            if (wr.opened)
                            {
                                ota_validation_validate_now("after the touch window", OTA_VALIDATION_MIN_STABLE_BEFORE_SLEEP_MS);
                                tw_button = wr.button;
                            }
                        }
                        if (tw_button)
                        {
                            /* A switch was pressed in the window: the wake-up of a button, with the display asleep as at any other wake-up */
                            ESP_LOGW("POWER MANAGER", "touch window: a switch was pressed, taken as a button wake-up");
                            wakeup_reason = BIT(ESP_SLEEP_WAKEUP_GPIO);
                            touch_wake_real_wake();
                        }
                        else
                        {
                            /* This only takes the button wake-up off the sleep, and goes on for what is left of the timer */
                            uint32_t tw_rest_ms;
                            if (touch_wake_rest(tw_total_ms, (esp_timer_get_time() - tw_t0_us) / 1000, &tw_rest_ms))
                            {
                                disable_gpio_wakeup();
                                timer_value = tw_rest_ms;
                                tw_resleep = true;
                                refused = false;
                                continue;
                            }
                            /* The timer was about to ring (or rang during the window): this is the timer wake-up (the GPIO wake-up is taken away below, once) */
                            ESP_LOGW("POWER MANAGER", "touch wake-up: the timer has ended, taken as a timer wake-up");
                            wakeup_reason = BIT(ESP_SLEEP_WAKEUP_TIMER);
                            touch_wake_real_wake();
                        }
                    }
                }
#endif

                /* The cell is read AT REST: first thing after the wake-up, before the e-paper restore (about 8 s of
                 * current), the Wi-Fi and the draws. One reading per wake-up feeds the battery tiers. */
                bw = battery_monitor_wake();
                disable_gpio_wakeup();

                if (bw.stay_down && bw.panel_act == BATTERY_PANEL_ACT_NONE)
                {
                    /* Empty, no USB, and the e-paper already says so: no e-paper, no Wi-Fi, no cycle. Lie down
                     * again. A press of a button does nothing here (with USB plugged it is not "stay down"). */
                    ESP_LOGW("POWER MANAGER", "battery empty, no USB: lying down again for %" PRIu32 " s",
                            battery_empty_sleep_ms() / 1000);
                    timer_value = battery_empty_sleep_ms();
                    lay_down = true;
                    /* Last step of the empty tier (the screen has been on the e-paper for N wake-ups): the cut. Returns
                     * only when nothing was cut (USB plugged, OTA, refresh, marker not written) */
                    if (bw.cut_due)
                        battery_policy_cut();
                    continue;
                }

                if (lvgl_tick_start() != ESP_OK)
                    ESP_LOGE("POWER MANAGER", "LVGL timer start errorr");

                display->display_driver->set_basemap(epd_get_basemap());
                ui_display_set_ready(true);     /* the e-paper can be drawn on again */

                if (bw.stay_down)
                {
                    /* The cell has just been confirmed empty: the screen once, then lie down (the e-paper keeps
                     * the message with no current) */
                    battery_policy_apply(&bw);
                    display->display_driver->sleep();
                    ui_display_set_ready(false);
                    lvgl_tick_stop();
                    timer_value = battery_empty_sleep_ms();
                    lay_down = true;
                    continue;
                }

                break;
            }

            if (lay_down)
            {
                /* Coming back from an empty cell (USB plugged, or it recovered): the Wi-Fi was off for hours, the
                 * widgets are due, start it whatever the last notification said */
                wifi_needed_to_start = true;
            }

            /* "Battery low" once (with the real value), or the widgets back after a low or empty episode */
            battery_policy_apply(&bw);

            if (wakeup_reason & BIT(ESP_SLEEP_WAKEUP_GPIO)) // ISR
            {
                ESP_LOGW("POWER MANAGER: ", "awake: GPIO");
                clock_source_log("button");
                clean_start_wifi();
                s_wifi_needed_to_stop = true;
                esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
                esp_event_post_to(state_manager_loop, CONFIG_EVENT, CONFIG_BEGIN_ISR, NULL, 0, portMAX_DELAY);
            }
            else if (wakeup_reason & BIT(ESP_SLEEP_WAKEUP_TIMER))
            {
                ESP_LOGW("POWER MANAGER: ", "awake: TIMER");
                clock_source_log("timer");
                if (wifi_needed_to_start == true)
                {
                    clean_start_wifi();
                    s_wifi_needed_to_stop = true;
                }
                xTaskNotifyGive(setup_task_handle[SCREEN_SCHEDULER_TASK]);
            }
        }
    }
}
