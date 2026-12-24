#include "touch_window_run.h"

#ifdef CONFIG_EKOS_TOUCH_WAKE

#include "EPD.h"
#include "UI.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "gt911.h"
#include "lvgl_tick.h"
#include "screen_manager.h"
#include "wifi_on_demand.h"

static const char *TAG = "TOUCH_WINDOW";

#define POLL_MS                 25          /* the switches and the touch count are looked at this often */
#define LOG_TOUCH_EVERY_MS      1000        /* a finger that stays gives a touch at every poll: one line per second is enough */
#define REST_WAIT_MS            1500        /* the finger that woke the board has this long to leave before the touch panel is given back */
#define USERS_WAIT_MS           45000       /* a press that is sending: 15 s of Wi-Fi, two requests of 8 s, the result drawn */
#define SCREEN_IDLE_WAIT_MS     30000       /* a screen change that was asked for: the e-paper refresh takes about 13 s */
#define QUIET_PROBE_MS          250         /* longer than the LVGL task's longest pause (LVGL_TASK_MAX_DELAY_MS): it has looked for something to draw */
#define QUIET_LOCK_MS           20000       /* a flush that runs holds the LVGL lock */
#define QUIET_ROUNDS            12
#define PANEL_GUARD_MS          1000        /* what epd_wait_flush_complete() leaves the panel to finish its own cycle */

/* A widget asked for the network (wifi_on_demand_acquire(), maybe from the LVGL task): only a flag, the window starts the station in its own task. */
static volatile bool s_wifi_wanted;

static bool wifi_ask(void)
{
    s_wifi_wanted = true;
    return true;
}

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

/* Brings the station up when a widget has asked and it is not up. The window's task only. */
static void serve_wifi(const touch_window_env_t *env, bool *used)
{
    if (!s_wifi_wanted)
        return;
    s_wifi_wanted = false;
    if (env->wifi_is_up())
        return;
    ESP_LOGI(TAG, "a widget asked for the network: starting the Wi-Fi");
    env->wifi_start();
    *used = true;
}

/* No flush is running and none is waiting to start: the last thing a window does before it stops LVGL. The e-paper refresh is a blocking call
 * in the LVGL task (disp_flush_monochrome(), the lock is held for all of it), and LVGL looks at what was invalidated every 150 ms at most. */
static void wait_display_quiet(void)
{
    EventGroupHandle_t eg = get_epd_event_group();
    for (int i = 0; i < QUIET_ROUNDS; i++)
    {
        xEventGroupClearBits(eg, EPD_EVENT_FLUSH_COMPLETE);
        vTaskDelay(pdMS_TO_TICKS(QUIET_PROBE_MS));
        if (!lvgl_lock(QUIET_LOCK_MS))
        {
            ESP_LOGW(TAG, "the LVGL lock is still held after %d ms: not waiting any longer", QUIET_LOCK_MS);
            return;
        }
        lvgl_unlock();
        if ((xEventGroupGetBits(eg) & EPD_EVENT_FLUSH_COMPLETE) == 0)
            return;                         /* nothing was sent to the e-paper during this look */
        vTaskDelay(pdMS_TO_TICKS(PANEL_GUARD_MS));
    }
    ESP_LOGW(TAG, "the display kept changing for %d looks: going on", QUIET_ROUNDS);
}

void touch_window_run(const touch_window_env_t *env, touch_window_result_t *out)
{
    display_t *display = get_main_display();
    gt911_t *g = gt911_get();
    const int64_t t_open = now_ms();
    bool wifi_used = false;
    bool button = false;
    int64_t last_log = 0;

    memset(out, 0, sizeof(*out));

    /* The switches become plain inputs (the wake source of the sleep is taken away): a press is looked at below. */
    env->prepare_buttons();

    /* The lock put the controller to sleep at this very wake-up (a noisy line, a touch that does not end): no window */
    if (gt911_is_asleep())
    {
        ESP_LOGW(TAG, "the touch controller sleeps (the lock took the listening away): no window");
        return;
    }

    /* The touch that woke the board is not given to the screen. A tap is over by now (the pre-filter has read it); a finger or an object that
     * stays is not a touch to act on: its release would be taken for a click on whatever is under it. The window does not open (nothing is
     * drawn, the board goes back to sleep and the lock deals with a contact that stays). */
    if (!gt911_wait_rest(g, REST_WAIT_MS))
    {
        ESP_LOGW(TAG, "the finger that woke the board is still on the screen after %d ms: no window", REST_WAIT_MS);
        return;
    }
    out->opened = true;

    /* The display and LVGL as the wake-up of a cycle brings them (power_manager_task.c), then the touch panel is given back */
    if (lvgl_tick_start() != ESP_OK)
        ESP_LOGE(TAG, "LVGL timer start error");
    display->display_driver->set_basemap(epd_get_basemap());
    ui_display_set_ready(true);
    gt911_exit_sleep(g);                    /* the controller is awake: it only gives the touch task its interrupt back */

    const uint32_t offers = touch_window_offers(TOUCH_WINDOW_CAUSE_TOUCH);
    if (offers & TOUCH_WINDOW_OFFER_WIFI_ON_DEMAND)
    {
        s_wifi_wanted = false;
        wifi_on_demand_open(wifi_ask);
    }

    touch_window_t w;
    touch_window_open(&w, t_open, CONFIG_EKOS_TOUCH_WINDOW_IDLE_S * 1000u, CONFIG_EKOS_TOUCH_WINDOW_MAX_S * 1000u);
    uint32_t seen = gt911_touch_count();
    ESP_LOGI(TAG, "window open: %lu s without a touch, %lu s at most, offers 0x%lx", (unsigned long)(w.idle_ms / 1000),
             (unsigned long)(w.max_ms / 1000), (unsigned long)offers);

    touch_window_state_t state = TOUCH_WINDOW_GOING;
    for (;;)
    {
        const int64_t t = now_ms();

        serve_wifi(env, &wifi_used);

        const uint32_t c = gt911_touch_count();
        if (c != seen)
        {
            seen = c;
            const bool refreshing = !screen_manager_is_idle();
            if (touch_window_touch(&w, t, refreshing) && t - last_log >= LOG_TOUCH_EVERY_MS)
            {
                last_log = t;
                ESP_LOGI(TAG, "touch #%lu at +%lu s", (unsigned long)w.touches, (unsigned long)((t - t_open) / 1000));
            }
        }

        if (env->button_low())
        {
            button = true;
            break;
        }
        state = touch_window_state(&w, t);
        if (state != TOUCH_WINDOW_GOING)
            break;
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
    ESP_LOGI(TAG, "window over: %s, %lu touch(es), %lu seen while the e-paper refreshed%s", button ? "a switch" : touch_window_state_str(state),
             (unsigned long)w.touches, (unsigned long)w.ignored, button ? " (taken as a press of a switch)" : "");

    /* No new request for the network. The widgets that hold it finish (a press that is sending, its result drawn); a request that came in just
     * before the close is served here too. */
    wifi_on_demand_close();
    const int64_t t_wait = now_ms();
    while (now_ms() - t_wait < USERS_WAIT_MS)
    {
        serve_wifi(env, &wifi_used);
        if (wifi_on_demand_users() == 0 && !s_wifi_wanted)
            break;
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
    if (wifi_on_demand_users() != 0)
        ESP_LOGW(TAG, "a widget still holds the network after %d ms: stopping it anyway", USERS_WAIT_MS);
    if (env->wifi_is_up())
    {
        env->wifi_stop();
        ESP_LOGI(TAG, "Wi-Fi stopped");
    }

    /* What the user did on the screen is on the e-paper before it is put to sleep: a screen change the side bar asked for (a full refresh),
     * then what LVGL still had to draw. */
    screen_manager_wait_idle(SCREEN_IDLE_WAIT_MS);
    wait_display_quiet();

    /* Back to what the power manager has before a sleep. The controller stays awake with no touch read (touch_wake_sleep_begin() decides). */
    gt911_hold(g);
    display->display_driver->sleep();
    ui_display_set_ready(false);
    if (lvgl_tick_stop() != ESP_OK)
        ESP_LOGE(TAG, "LVGL timer stop error");

    out->end = state;
    out->button = button;
    out->wifi_used = wifi_used;
    out->touches = w.touches;
    out->ignored = w.ignored;
    out->duration_ms = (uint32_t)(now_ms() - t_open);
    ESP_LOGI(TAG, "window closed after %lu s", (unsigned long)(out->duration_ms / 1000));
}

#endif /* CONFIG_EKOS_TOUCH_WAKE */
