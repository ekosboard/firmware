#include "clock_source.h"
#include "filesystem_interface.h"
#include "timezone_config.h"
#include "wifi.h"

/* Initializes SNTP to synchronize ESP32 system time with an NTP server. */
/* The timezone is not decided here: it is the one the user set through the API (stored posix_tz, Europe/Paris */
/* when none, see timezone_config.h). It is applied again here (no change when it was already) so that the local */
/* time that is logged and stored is the one of the zone in the NVS. */
/* @Return: */
/*     - ESP_OK on successful time update */
/*     - ESP_FAIL if synchronization fails. */
esp_err_t init_sntp(void)
{
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    /* Called after every time the clock is set by SNTP, a late answer included: the board records that SNTP set it (fw#68). */
    config.sync_cb = clock_source_note_sntp;
    esp_netif_sntp_init(&config);

    if (esp_netif_sntp_sync_wait(pdMS_TO_TICKS(10000)) != ESP_OK) 
    {
        ESP_LOGE("wifi SNTP", "Failed to update system time within 10s timeout");
        return ESP_FAIL;
    }

    time_t now = time(NULL);
    struct tm timeinfo;
    char strftime_buf[64];

    timezone_config_apply();
    localtime_r(&now, &timeinfo);
    strftime(strftime_buf, sizeof(strftime_buf), "%c", &timeinfo);
    nvs_setup_state_write_timestamp((int64_t)now);

    ESP_LOGI("wifi SNTP", "The current local date/time is: %s", strftime_buf);

    esp_netif_sntp_deinit();
    return ESP_OK;
}
