#include "EPD.h"
#include "HTTP_server.h"
#include "UI.h"
#include "esp_err.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_wifi_types_generic.h"
#include "filesystem_interface.h"
#include "freertos/idf_additions.h"
#include "freertos/projdefs.h"
#include "i2c_manager.h"
#include "input_manager.h"
#include "main.h"
#include "ota_context.h"
#include "ota_validation.h"
#include "ota_screen.h"
#include "portmacro.h"
#include "spi_manager.h"
#include "state_manager.h"
#include "wifi.h"
#include <stdbool.h>
#include "screen_manager.h"
#include "wifi_switch.h"
#include "provider_manager.h"
#include "battery_policy.h"

#ifdef CONFIG_USE_GT911
#include "gt911.h"
#endif

static const char *TAG = "STATE_INIT_HANDLER";

/* One line for the "Offline" screen, from what the Wi-Fi event handler recorded. */
static const char *wifi_failed_reason_text(const wifi_link_info_t *link, char *buf, size_t len)
{
    switch (link->reason)
    {
        case WIFI_LINK_REASON_WRONG_PASSWORD:       return "Wrong password, or the network refused EKOS.";
        case WIFI_LINK_REASON_NETWORK_NOT_FOUND:    return "Network not found. Is the router on?";
        case WIFI_LINK_REASON_TIMEOUT:              return "The network did not answer in time.";
        case WIFI_LINK_REASON_NO_IP:                return "Connected, but the network gave no address.";
        default:
            snprintf(buf, len, "Could not connect (code %d).", link->reason_code);
            return buf;
    }
}

/* This function handles the initialization state of the system.
 * It is triggered by events posted to the state_manager_loop
 * and ensures that all required components (hardware, UI, and network)
 * are properly set up before transitioning to the next phase. */
void state_init_handler(void *handler_arg, esp_event_base_t base, int32_t id, void *event_data)
{
    TaskHandle_t *setup_task_handle = (TaskHandle_t*)handler_arg;
    static bool need_config = false;

    switch (id)
    {
        case INIT_BEGIN:
            ota_context_init();
            esp_event_post_to(state_manager_loop,
                    INIT_EVENT,
                    INIT_SETUP_HW,
                    NULL,
                    0,
                    portMAX_DELAY);

            break;


        case INIT_SETUP_HW:
            if (setup_persistent_state() == ESP_OK)
            {
                // I2C toujours initialisé - utilisé par touch, providers, et pogo
                if (i2c_manager_init() != ESP_OK)
                {
                    ESP_LOGE(TAG, "I2C init failed — aborting HW setup");
                    break;
                }

                if (setup_spi_bus() != ESP_OK)
                {
                    ESP_LOGE(TAG, "SPI init failed — aborting HW setup");
                    break;
                }

#ifdef CONFIG_USE_GT911
                gpio_install_isr_service(0);
                if (gt911_init(i2c_manager_get_bus()) != ESP_OK)
                {
                    ESP_LOGW(TAG, "GT911 init failed — touch unavailable");
                }
#endif
                // Init des data providers - non bloquant, les erreurs sont log
                provider_manager_init();

                /* A start on an empty cell with no USB (the end of a discharge: the cell cuts out, comes
                 * back, boots, the Wi-Fi sags it again) lies down instead of going on. Returns at once on a
                 * cell that is not empty, or on USB. */
                battery_policy_boot_hold();
                esp_event_post_to(state_manager_loop,
                        INIT_EVENT,
                        INIT_SETUP_UI,
                        NULL,
                        0,
                        portMAX_DELAY);
            }
            else
            {
                ESP_LOGE(TAG, "setup_persistent_state failed — boot stopped");
            }
            break;


        case INIT_SETUP_UI:
            ESP_LOGI("INIT_SETUP_UI", "");
            if (init_ui() == ESP_OK)
            {
                /* The logo; the Wi-Fi line follows when the saved network is joined (INIT_WIFI_CHECK) */
                draw_screen_splash(NULL);
                epd_wait_flush_complete(pdMS_TO_TICKS(10000));
                /* The screen of the update (the task reads the OTA session, ota_context_init() ran at INIT_BEGIN) */
                ota_screen_task_start();
                /* Healthy point of the OTA rollback: NVS and LittleFS mounted, hardware and
                 * LVGL up, first frame sent. Independent of Wi-Fi and of the HTTP server. */
                ota_validation_healthy();
                xTaskNotifyGive(setup_task_handle[SETUP_UI_TASK]);
                esp_event_post_to(state_manager_loop,
                        INIT_EVENT,
                        INIT_SETUP_NET,
                        NULL,
                        0,
                        portMAX_DELAY);
            }
            break;

        case INIT_SETUP_NET:
            //FIXME: gestion erreur
            init_input_manager_task();
            init_wifi();

            if (init_wifi_switch_queue() != ESP_OK)
            {
                ESP_LOGE("INIT_SETUP_NET", "init_wifi_switch_queue failed!");
            }

            if (init_widget_update_queue() != ESP_OK)
            {
                ESP_LOGE("INIT_SETUP_NET", "init_widget_update_queue failed!");
            }

            esp_event_post_to(state_manager_loop,
                    INIT_EVENT,
                    INIT_WIFI_CHECK,
                    NULL,
                    0,
                    portMAX_DELAY);
            break;

        case INIT_WIFI_CHECK:
            if (nvs_setup_state_read_network_status() != STA_CONNECTED)
            {
                ESP_LOGI("INIT_WIFI_CHECK", "STA_CONNECTED = NOT!");
                need_config = true;
                wifi_start_ap();
                esp_event_post_to(state_manager_loop,
                        INIT_EVENT,
                        INIT_END,
                        NULL,
                        0,
                        portMAX_DELAY);
            }
            else
            {
                ESP_LOGI("INIT_WIFI_CHECK", "STA_CONNECTED = OK");
                //TODO: mettre ca dans une/plusieurs task
                wifi_init_sta();
                ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
                esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
                ESP_ERROR_CHECK(esp_wifi_start());
                start_mdns_service();

                EventBits_t wifi_event_bits = xEventGroupWaitBits(
                        s_wifi_event_group,
                        WIFI_STA_CONNECTED_BIT | WIFI_STA_FAIL_BIT,
                        pdFALSE,
                        pdFALSE,
                        portMAX_DELAY);

                if (wifi_event_bits & WIFI_STA_CONNECTED_BIT)
                {
                    if (lvgl_lock(-1))
                    {
                        wifi_ap_record_t ap_info;
                        if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK)
                        {
                            splash_screen_set_wifi_state((char*)ap_info.ssid);
                        }
                        lvgl_unlock();
                    }


                    epd_wait_flush_complete(pdMS_TO_TICKS(10000));
                    esp_event_post_to(state_manager_loop,
                            INIT_EVENT,
                            INIT_END,
                            NULL,
                            0, portMAX_DELAY);
                }
                else if (wifi_event_bits & WIFI_STA_FAIL_BIT)
                {
                    /* The saved network cannot be joined (router off or not back yet, password changed).
                     * Nothing is erased and the access point is not opened: the credentials and
                     * network_status stay as they are, the board goes on with its normal cycle
                     * (widgets, sleep) and tries the Wi-Fi again at its next wake. The screen says why. */
                    wifi_link_info_t link;
                    char ssid[WIFI_STA_SSID_MAX_LEN];
                    char reason[48];
                    wifi_link_get(&link);
                    wifi_link_get_ssid(ssid, sizeof(ssid));
                    ESP_LOGW("INIT_WIFI_CHECK", "STA FAIL: %s (code %d), the saved network is kept",
                            wifi_link_reason_str(link.reason), link.reason_code);

                    /* No saved SSID: "offline_unknown" (no network saved), with no reason line */
                    draw_screen_offline(ssid, ssid[0] != '\0' ? wifi_failed_reason_text(&link, reason, sizeof(reason)) : NULL);
                    epd_wait_flush_complete(pdMS_TO_TICKS(10000));

                    /* Keeps it up WIFI_FAILED_SCREEN_HOLD_MS so that it can be read, or until a press
                     * on a switch loads another screen. The switches work during the hold. */
                    for (uint32_t waited = 0;
                            waited < WIFI_FAILED_SCREEN_HOLD_MS && screen_offline_is_shown();
                            waited += 200)
                    {
                        vTaskDelay(pdMS_TO_TICKS(200));
                    }

                    esp_event_post_to(state_manager_loop,
                            INIT_EVENT,
                            INIT_END,
                            NULL,
                            0, portMAX_DELAY);
                }
            }
            break;

        case INIT_END:
            if (need_config)
            {
                ESP_LOGI("INIT_END", "Need config = yes");
                esp_event_post_to(state_manager_loop,
                        CONFIG_EVENT,
                        CONFIG_BEGIN,
                        NULL,
                        0,
                        portMAX_DELAY);
            }
            else if (ota_validation_booted_pending())
            {
                /* An OTA update was just installed: stay in the config state for POST_UPDATE_WINDOW_MS so
                 * that the app can read the new version, instead of sleeping ~35 s after the boot. */
                ESP_LOGW("INIT_END", "Need config = no, but this image was just installed by OTA: config window of %d min",
                        POST_UPDATE_WINDOW_MS / 60000);
                esp_event_post_to(state_manager_loop,
                        CONFIG_EVENT,
                        CONFIG_BEGIN_POST_UPDATE,
                        NULL,
                        0,
                        portMAX_DELAY);
            }
            else 
            {
                ESP_LOGI("INIT_END", "Need config = no");
                esp_event_post_to(state_manager_loop,
                        CONFIG_EVENT,
                        CONFIG_EXIT,
                        NULL,
                        0,
                        portMAX_DELAY);
            }
            break;

        default:
            ESP_LOGW("INIT", "Événement inconnu %ld", id);
            break;
    }
}
