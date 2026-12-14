#include "HTTP_server.h"
#include "EPD.h"
#include "UI.h"
#include "config_timeout_ctx.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "freertos/idf_additions.h"
#include "freertos/projdefs.h"
#include "config_dismiss.h"
#include "input_chord.h"
#include "input_manager.h"
#include "main.h"
#include "state_manager.h"
#include "wifi.h"
#include "screen_manager.h"
#include "side_bar_status.h"

#ifdef CONFIG_USE_GT911
#include "gt911.h"
#endif

/* The "Config mode" screen (design spec 3.11): the SSID and the IP address of the board, the address the app
 * uses. It replaces the screen on the display until the first change of the layout made from the app (fw#70:
 * widget_manager_task shows the widget screen again), a short press on a switch or a tap (config_dismiss.c), or the
 * end of the session. Dismissing it touches neither the HTTP server nor the timer, and nothing draws it again in
 * the same window. ssid NULL: no Wi-Fi connection. */
static void show_config_screen(bool connected)
{
#ifdef CONFIG_EKOS_SYSTEM_SCREEN_CONFIG
    char ip[16] = "";
    wifi_ap_record_t ap_info;
    const char *ssid = NULL;

    if (connected && esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK)
    {
        ssid = (const char *)ap_info.ssid;
        esp_netif_ip_info_t ip_info;
        if (esp_netif_sta != NULL && esp_netif_get_ip_info(esp_netif_sta, &ip_info) == ESP_OK)
            snprintf(ip, sizeof(ip), IPSTR, IP2STR(&ip_info.ip));
    }

    /* The widgets are drawn behind the screen (not loaded, so nothing reaches the e-paper): the app may edit or erase
     * one during the window, which needs it drawn (an erase of an undrawn widget panics, see "Known issues"). */
    lvgl_prepare_screen(get_active_screen());
    config_dismiss_register();
    draw_screen_config(ssid, ip);
    epd_wait_flush_complete(pdMS_TO_TICKS(10000));
#else
    (void)connected;
#endif
}

#ifdef CONFIG_EKOS_SYSTEM_SCREEN_CONFIG
/* True when the station has an address (the connected bit of the Wi-Fi event group). */
static bool wifi_link_is_connected_now(void)
{
    return (xEventGroupGetBits(s_wifi_event_group) & WIFI_STA_CONNECTED_BIT) != 0;
}
#endif

/* Draws the widgets of the active screen: a draw, then a forced refresh of the e-paper. */
static void draw_active_screen(display_t *display)
{
    xEventGroupClearBits(get_epd_event_group(), EPD_EVENT_FLUSH_COMPLETE);
    notify_screen_manager(SCREEN_ACTION_DRAW_ONLY, display->active_screen);
    epd_wait_flush_complete(pdMS_TO_TICKS(5000));

    xEventGroupClearBits(get_epd_event_group(), EPD_EVENT_FLUSH_COMPLETE);
    notify_screen_manager(SCREEN_ACTION_FORCE_REFRESH, display->active_screen);
    epd_wait_flush_complete(pdMS_TO_TICKS(12000));
}

void state_config_handler(void* handler_arg, esp_event_base_t base, int32_t id, void* event_data)
{
    TaskHandle_t *setup_task_handle = (TaskHandle_t*)handler_arg;
    display_t *display = get_main_display();

    switch (id)
    {
        case CONFIG_BEGIN:
            ESP_LOGI("CONFIG_BEGIN", "");
            side_bar_status_set_config(true);       /* the gear of the side bar, at the next draw of the widgets */
            xTaskCreate(http_server,
                    "http_server",
                    4096,
                    NULL,
                    4,
                    NULL
                    );

            config_timeout_ctx_set_timeout(DEFAULT_TIMEOUT_MS);
            xTaskNotify(setup_task_handle[SETUP_TIMEOUT_TASK], DEFAULT_TIMEOUT_MS, eSetValueWithOverwrite);

            EventBits_t wifi_event_bits = xEventGroupWaitBits(
                    s_wifi_event_group,
                    WIFI_STA_CONNECTED_BIT | WIFI_STA_FAIL_BIT,
                    pdFALSE,
                    pdFALSE,
                    portMAX_DELAY);

            if (wifi_event_bits & WIFI_STA_CONNECTED_BIT)
            {
                /* After the setup wizard: "Connected" (draw_screen_wifi_connected waits for a reset confirmation) */
                wifi_ap_record_t ap_info;
                if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK)
                {
                    draw_screen_wifi_connected((const char *)ap_info.ssid);
                }
            }
            break;

        case CONFIG_SAVE:
            break;

        case CONFIG_BEGIN_ISR:
        {
            ESP_LOGI("CONFIG_BEGIN_ISR", "");
            side_bar_status_set_config(true);
            /* A user who woke the board with both buttons held is in the middle of the reset gesture: its confirmation
             * screen owns the display, so wait for the answer before the Wi-Fi wait and the setup screen. A
             * cancelled gesture goes on below as any wake-up. */
            input_chord_wait_idle(INPUT_CHORD_WAIT_MS);

            /* Waits for the end of the attempt that clean_start_wifi() started: connected, or failed for good
             * (retries used up), whichever comes first, but not more than SETUP_STA_WAIT_MS (the attempt is then
             * dropped by wifi_ap_open()). Both bits are clear when the Wi-Fi starts, so an old one cannot end
             * the wait at once. */
            TickType_t wait_start = xTaskGetTickCount();
            xEventGroupWaitBits(
                    s_wifi_event_group,
                    WIFI_STA_CONNECTED_BIT | WIFI_STA_FAIL_BIT,
                    pdFALSE,
                    pdFALSE,
                    pdMS_TO_TICKS(SETUP_STA_WAIT_MS));

            uint32_t window_ms = DEFAULT_TIMEOUT_MS;
            bool no_setup_network = false;      /* no Wi-Fi and the access point could not be opened either */
            wifi_link_info_t link;
            wifi_link_get(&link);
            ESP_LOGI("CONFIG_BEGIN_ISR", "station %s after %lu ms of waiting",
                    wifi_link_state_str(link.state),
                    (unsigned long)((xTaskGetTickCount() - wait_start) * portTICK_PERIOD_MS));
            if (link.state != WIFI_LINK_CONNECTED)
            {
                /* A press on a switch, and the saved network was not joined within the wait (router off,
                 * password changed, nothing saved): this is the user's gesture that opens the setup access
                 * point, for a bounded window. Nothing else opens it after a failure (O4). A server without
                 * an address would be of no use. */
                ESP_LOGW("CONFIG_BEGIN_ISR", "no Wi-Fi (%s): opening the setup access point for %d min",
                        wifi_link_state_str(link.state), SETUP_AP_WINDOW_MS / 60000);
                window_ms = SETUP_AP_WINDOW_MS;
                if (wifi_ap_open() != ESP_OK)
                    no_setup_network = true;
            }

            xTaskCreate(http_server,
                    "http_server",
                    4096,
                    NULL,
                    4,
                    NULL
                    );

            config_timeout_ctx_set_timeout(window_ms);
            xTaskNotify(setup_task_handle[SETUP_TIMEOUT_TASK], window_ms, eSetValueWithOverwrite);

            /* Joined: "Config mode" with the address. Not joined and the access point is open: its own screen
             * (wifi_ap_open drew it). Not joined and no access point: "Config mode" without Wi-Fi. */
            if (link.state == WIFI_LINK_CONNECTED)
                show_config_screen(true);
            else if (no_setup_network)
                show_config_screen(false);

            /* No screen of the system came (the "Config mode" screen is not built in): the widgets stay on the display
             * and the side bar says that the board is awake for the app, in a partial refresh of its STATUS zone
             * (SPEC 4.2). Otherwise the gear is drawn with the widgets, when that screen is dismissed. */
            if (ui_system_screen_shown() == UI_SYS_NONE)
                side_bar_status_refresh();

            resume_input_manager_task();
#ifdef CONFIG_USE_GT911
            gt911_exit_sleep(gt911_get());
#endif
            break;
        }

        case CONFIG_BEGIN_POST_UPDATE:
            /* Boot of an image just installed by OTA (see INIT_END): the config state, like after a
             * press on a switch, but entered from the boot and for POST_UPDATE_WINDOW_MS only. The widgets
             * are drawn as CONFIG_EXIT does, without going to sleep: the timeout task posts CONFIG_EXIT when
             * the window ends (POST /api/system/config/timeout/extend restarts it), which stops the
             * server and lets the board sleep as usual. */
            ESP_LOGW("CONFIG_BEGIN_POST_UPDATE", "config window of %d min after an OTA update", POST_UPDATE_WINDOW_MS / 60000);
            side_bar_status_set_config(true);
            xTaskCreate(http_server,
                    "http_server",
                    4096,
                    NULL,
                    4,
                    NULL
                    );

            config_timeout_ctx_set_timeout(POST_UPDATE_WINDOW_MS);
            xTaskNotify(setup_task_handle[SETUP_TIMEOUT_TASK], POST_UPDATE_WINDOW_MS, eSetValueWithOverwrite);

            /* The update manager does not run during the window, so the widgets would sit there drawn but empty
             * (a blank panel for 5 minutes, seen on the board): "Config mode" says that the board is awake for the
             * app. The widgets are drawn when the window ends (CONFIG_EXIT). Without the screen
             * (CONFIG_EKOS_SYSTEM_SCREEN_CONFIG off) or without Wi-Fi: the widgets, as before. */
#ifdef CONFIG_EKOS_SYSTEM_SCREEN_CONFIG
            if (wifi_link_is_connected_now())
                show_config_screen(true);
            else
#endif
                draw_active_screen(display);

            /* The update manager does not run in this window: the data of the widgets are fetched now (in a task of
             * its own, once the station and the time are there), so that they are on the widgets when "Config mode"
             * is dismissed or the window ends. */
            widget_manager_refresh_data();
            break;

        case CONFIG_EXIT:
            ESP_LOGI("CONFIG_EXIT", "ENTER");
            if (get_server_handler() != NULL) 
            {
                stop_webserver();
                ESP_LOGI("CONFIG_EXIT", "Stop webserver");
            }

            /* The setup window is over (or the setup is done): station only again, and a station that is
             * not joined tries its saved network, so that the cycle below goes on as at any other wake. */
            wifi_stop_ap();

            /* Before the draw: the widgets come back without the gear (the draw is followed by a full refresh) */
            side_bar_status_set_config(false);
            draw_active_screen(display);

            suspend_input_manager_task();
#ifdef CONFIG_USE_GT911
            gt911_enter_sleep(gt911_get());
#endif

            xTaskNotifyGive(setup_task_handle[SCREEN_SCHEDULER_TASK]);
            ESP_LOGI("CONFIG_EXIT", "EXIT");
            break;

        default:
            ESP_LOGW("CONFIG", "Événement inconnu %ld\n", id);
            break;
    }

}

