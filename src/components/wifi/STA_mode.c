#include "esp_err.h"
#include "esp_wifi.h"
#include "wifi.h"

static const char *TAG = "wifi STA_mode";

/* The SSID the driver holds, as a C string. A 32 byte SSID fills sta.ssid with no zero after it. */
static void sta_ssid_text(const wifi_config_t *config, char *out)
{
    memcpy(out, config->sta.ssid, sizeof(config->sta.ssid));
    out[sizeof(config->sta.ssid)] = '\0';
}

/* Checks if the ESP32 is already connected to the network specified by the given SSID. */
/* @Parameters: */
/* - A pointer to a string containing the SSID of the network to check. */
/* @Return: */
/* - ESP_OK: If the ESP32 is not connected or is connected to a different network. */
/* - ESP_FAIL: If the ESP32 is already connected to the network with the given SSID. */
esp_err_t wifi_connected_to(char *ssid)
{
    wifi_mode_t current_mode;
    esp_wifi_get_mode(&current_mode);

    if (current_mode == WIFI_MODE_STA || current_mode == WIFI_MODE_APSTA)
    {
        // Si en STA || APSTA, check si une connexion est active
        wifi_ap_record_t ap_info;
        if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK)
        {
            // Check si le SSID est différent avant de changer
            if (strcmp((char*)ap_info.ssid, ssid) == 0)
            {
                // Pas besoin de changer de réseau
                return ESP_FAIL;
            }
        }
    }
    return ESP_OK;
}

/* Initializes the STA (station) configuration by reading the Wi-Fi credentials stored in NVS (Non-Volatile Storage) and applying them to the ESP32's Wi-Fi interface. */
/* @Return: */
/* - ESP_OK: If the Wi-Fi configuration was successfully applied. */
/* - ESP_FAIL: If an error occurs while reading the Wi-Fi credentials from NVS or applying the configuration. */
esp_err_t wifi_init_sta(void)
{
    esp_err_t err;
    wifi_config_t wifi_config = {
        .sta = {
            .ssid = {0},
            .password = {0}
        },
    };
    /* nvs_get_str() needs room for the terminating zero: a 32 byte SSID (or a 64 byte password), which
     * the API accepts, does not fit the driver's own arrays (sta.ssid[32], sta.password[64], no zero
     * at the end), so it is read into a buffer one byte longer and copied without it. */
    char ssid[sizeof(wifi_config.sta.ssid) + 1] = {0};
    char pass[sizeof(wifi_config.sta.password) + 1] = {0};
    err = nvs_wifi_read_credential(ssid, sizeof(ssid), pass, sizeof(pass));
    if (err != ESP_OK)
    {
        memset(pass, 0, sizeof(pass));
        ESP_LOGI(TAG, "ERREUR: %s", esp_err_to_name(err));
        return ESP_FAIL;
    }
    memcpy(wifi_config.sta.ssid, ssid, sizeof(wifi_config.sta.ssid));
    memcpy(wifi_config.sta.password, pass, sizeof(wifi_config.sta.password));
    memset(pass, 0, sizeof(pass));
    ESP_LOGI(TAG, "READ: SSID: %s", ssid);
    /* No ESP_ERROR_CHECK: a stored value the driver refuses (a password it finds too short, say) must
     * not make the board abort at every boot. */
    err = esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_wifi_set_config refused the saved network: %s", esp_err_to_name(err));
        return err;     /* not ESP_FAIL, which means "nothing saved" above */
    }
    return ESP_OK;
}

/* Starts the Wi-Fi connection in station mode, checks if a connection to the stored SSID is already active, and attempts to connect. Then waits for either a successful connection or a failure event. */
/* @Return: */
/* - ESP_OK: If the connection to the Wi-Fi network was successfully established. */
/* - ESP_FAIL: If the connection fails or if the SSID is already connected. */
/* @Notes: */
/* This function calls wifi_init_sta() to initialize the STA configuration and wifi_connected_to() to verify if the ESP32 is already connected to the specified network. */
/* @@It waits until the ESP32 is either connected or the connection attempt fails. */
esp_err_t wifi_start_sta(void)
{
    esp_err_t err;
    wifi_config_t wifi_config;

    err = wifi_init_sta();
    if (err != ESP_OK)
        return ESP_FAIL;

    err = esp_wifi_get_config(WIFI_IF_STA, &wifi_config);
    if (err != ESP_OK)
        return ESP_FAIL;

    char ssid[sizeof(wifi_config.sta.ssid) + 1];
    sta_ssid_text(&wifi_config, ssid);
    err = wifi_connected_to(ssid);
    if (err != ESP_OK)
        return ESP_FAIL;

    xEventGroupClearBits(s_wifi_event_group, WIFI_STA_CONNECTED_BIT | WIFI_STA_FAIL_BIT);
    wifi_event_reset_retry();
    wifi_event_hold_sta(false);     /* asked on purpose: the setup access point does not stop it */
    wifi_link_attempt_begin();
    esp_wifi_connect();

    /* Waiting until either the connection is established (WIFI_STA_CONNECTED_BIT) or connection failed for the maximum
     * number of re-tries (WIFI_STA_FAIL_BIT). The bits are set by event_handler() (see above) */
    EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group,
                                           WIFI_STA_CONNECTED_BIT | WIFI_STA_FAIL_BIT,
                                           pdFALSE,
                                           pdFALSE,
                                           portMAX_DELAY);

    if (bits & WIFI_STA_CONNECTED_BIT)
    {
        ESP_LOGI(TAG, "Connected to ap SSID:%s", ssid);
        nvs_setup_state_write_network_status(STA_CONNECTED);
        return ESP_OK;
    }
    else if (bits & WIFI_STA_FAIL_BIT)
    {
        ESP_LOGI(TAG, "Failed to connect to SSID:%s", ssid);
        /* network_status is left alone: a failure does not make the board open its setup access point
         * by itself at the next boot (see api_connect_done() in wifi_link.c). */
        return ESP_FAIL;
    }
    else
    {
        ESP_LOGE(TAG, "UNEXPECTED EVENT");
        return ESP_FAIL;
    }
}

/* Checks that a network is saved and hands it to the driver. Nothing is started.
 * @Return:
 * - ESP_OK: the saved network is loaded, wifi_connect_begin() can follow.
 * - ESP_ERR_NOT_FOUND: nothing saved.
 * - other: the driver refuses what is saved. */
esp_err_t wifi_connect_prepare(void)
{
    esp_err_t err = wifi_init_sta();
    return (err == ESP_FAIL) ? ESP_ERR_NOT_FOUND : err;
}

/* Starts a connection attempt with the network wifi_connect_prepare() loaded, and returns at once:
 * the result is read with wifi_link_get() (GET /api/system/wifi/status). The stored network status is
 * written when the attempt ends (wifi_link.c), as wifi_start_sta() does after waiting.
 * @Return:
 * - ESP_OK: attempt started, or the station is already connected to this network.
 * - other: esp_wifi_connect() failed (driver not started). */
esp_err_t wifi_connect_begin(void)
{
    wifi_config_t wifi_config;
    esp_err_t err = esp_wifi_get_config(WIFI_IF_STA, &wifi_config);
    if (err != ESP_OK)
        return err;

    char ssid[sizeof(wifi_config.sta.ssid) + 1];
    sta_ssid_text(&wifi_config, ssid);
    if (wifi_connected_to(ssid) != ESP_OK)
    {
        wifi_link_api_connect_already_connected();
        return ESP_OK;
    }

    xEventGroupClearBits(s_wifi_event_group, WIFI_STA_CONNECTED_BIT | WIFI_STA_FAIL_BIT);
    wifi_event_reset_retry();
    wifi_event_hold_sta(false);     /* asked on purpose (the app): the setup access point does not stop it */
    wifi_link_api_connect_requested();
    wifi_link_attempt_begin();

    wifi_ap_record_t ap_info;
    if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK)
    {
        /* Linked to another network: esp_wifi_connect() would do nothing. The disconnection event
         * makes the event handler connect again, with the network wifi_connect_prepare() loaded. */
        err = esp_wifi_disconnect();
    }
    else
    {
        err = esp_wifi_connect();
    }
    if (err != ESP_OK && err != ESP_ERR_WIFI_CONN)
    {
        ESP_LOGE(TAG, "esp_wifi_connect failed: %s", esp_err_to_name(err));
        wifi_link_attempt_failed();
        return err;
    }
    return ESP_OK;
}
