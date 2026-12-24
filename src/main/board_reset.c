#include "board_reset.h"
#include "device_info.h"
#include "esp_log.h"
#include "esp_system.h"
#include "filesystem_interface.h"
#include "nvs_auth.h"
#include "timezone_config.h"
#include "config_session_store.h"
#include "time_format_store.h"
#include "touch_wake_store.h"
#include "ota_validation.h"

static const char *TAG = "BOARD_RESET";

/* A reset that fails the same way at every boot must not erase the user's new data at every boot for ever:
 * after this many boots that started to finish it, it is given up (loudly). */
#define BOARD_RESET_MAX_TRIES   5

/* Records a step that failed; the marker stays so that the next boot redoes everything. */
static void step(esp_err_t err, const char *what, bool *ok)
{
    if (err == ESP_OK)
    {
        ESP_LOGI(TAG, "%s: done", what);
    }
    else
    {
        ESP_LOGE(TAG, "%s: FAILED (%s)", what, esp_err_to_name(err));
        *ok = false;
    }
}

esp_err_t board_reset_gate(board_reset_level_t level)
{
    if (level != BOARD_RESET_NETWORK && level != BOARD_RESET_FACTORY)
        return ESP_ERR_INVALID_ARG;

    esp_err_t err = nvs_reset_marker_write((uint8_t)level);
    if (err != ESP_OK)
        ESP_LOGE(TAG, "gate NOT written (%s): nothing was changed", esp_err_to_name(err));
    else
        ESP_LOGW(TAG, "gate written: %s reset will be finished at the start of the next boot",
                level == BOARD_RESET_FACTORY ? "FACTORY" : "NETWORK");
    return err;
}

void board_reset_restart(void)
{
    /* A freshly installed image that is still pending would roll back at this reset (see ota_validation.h) */
    ota_validation_validate_now("before reset", 0);
    ESP_LOGW(TAG, "restarting");
    esp_restart();
}

void board_reset_resume_pending(void)
{
    /* setup_persistent_state() runs later and calls it again: a second call does nothing */
    if (nvs_init_interface() != ESP_OK)
    {
        ESP_LOGE(TAG, "NVS is not usable: cannot look for a pending reset");
        return;
    }

    uint8_t level = 0, tries = 0;
    esp_err_t err = nvs_reset_marker_read(&level, &tries);
    if (err == ESP_ERR_NVS_NOT_FOUND)
        return;     /* the normal case */

    if (err != ESP_OK || (level != BOARD_RESET_NETWORK && level != BOARD_RESET_FACTORY))
    {
        ESP_LOGE(TAG, "unreadable reset marker (%s, level %u): dropped", esp_err_to_name(err), level);
        nvs_reset_marker_clear();
        return;
    }

    if (tries >= BOARD_RESET_MAX_TRIES)
    {
        ESP_LOGE(TAG, "the %s reset failed %u times: given up, the marker is dropped",
                level == BOARD_RESET_FACTORY ? "factory" : "network", tries);
        nvs_reset_marker_clear();
        return;
    }
    nvs_reset_marker_set_tries(tries + 1);

    ESP_LOGW(TAG, "a %s reset was confirmed and is not finished: finishing it now (attempt %u)",
            level == BOARD_RESET_FACTORY ? "FACTORY" : "NETWORK", tries + 1);

    bool ok = true;

    /* Level 1 (and 2). The first step is the one that matters for a power cut: with network_status -1 the
     * board starts in "not configured" state and opens its setup access point, whatever else is left. */
    step(nvs_setup_state_write_network_status(-1), "network_status = not configured", &ok);
    step(nvs_wifi_forget_network(), "forget the Wi-Fi network (ours and the driver's copy)", &ok);
    {
        auth_config_t auth;
        nvs_auth_config_set_defaults(&auth);    /* DISABLED, new random token */
        step(nvs_auth_config_save(&auth), "authentication: DISABLED, new token", &ok);
    }

    if (level == BOARD_RESET_FACTORY)
    {
        device_info_t defaults;
        device_info_set_defaults(&defaults);

        step(nvs_setup_state_write_screen_id(0), "active screen = 0", &ok);
        step(nvs_ap_erase_password(), "setup access point password erased (a new one at the next opening)", &ok);
        step(timezone_config_erase(), "timezone back to the default (Europe/Paris)", &ok);
        step(config_session_store_erase(), "config session display back to the default (screen)", &ok);
        step(time_format_store_erase(), "time format back to the default (24h)", &ok);
        step(touch_wake_store_erase(), "touch wake-up back to off, no range", &ok);
        /* Only these two keys: the serial number, written at production, is never touched. They are rewritten,
         * not erased: device_info_load() stops at the first missing key. */
        step(device_info_set_name(defaults.device_name), "device name back to the default", &ok);
        step(device_info_set_hostname(defaults.hostname), "host name back to the default", &ok);

        int removed = 0;
        step(lfs_erase_user_data(&removed), "widget instances, screen lists and schedule", &ok);
        ESP_LOGI(TAG, "%d files removed from LittleFS", removed);
    }

    if (ok)
    {
        step(nvs_reset_marker_clear(), "marker cleared", &ok);
        if (ok)
            ESP_LOGW(TAG, "reset finished");
    }
    else
    {
        ESP_LOGE(TAG, "reset NOT finished: the marker stays, the next boot tries again");
    }
}
