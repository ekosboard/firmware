#include "device_info.h"
#include "esp_app_desc.h"
#include "esp_err.h"
#include "esp_log.h"
#include "lwip/err.h"
#include "main.h"
#include "nvs_auth.h"
#include "widget.h"

static const char *TAG = "SETUP_PERSISTANT_STATE";
static esp_err_t sync_firmware_version(void);

/* Initializes the system state, including storage and default configuration. */
/* @Parameters: */
/*    - None */
/* @Behavior: */
/*    - Initializes the default event loop. */
/*    - Initializes the NVS storage interface. */
/*    - Mounts the LFS partition (once for the whole run, never unmounted) and syncs the widget templates and their index. */
/*    - Reads the setup state from NVS; if not found, writes default values. */
/* @Return: */
/*    - ESP_OK on success. */
/*    - An error code if initialization fails. */
esp_err_t setup_persistent_state(void)
{
    setup_state_t setup_state;
    esp_err_t err = ESP_OK;

    err = esp_event_loop_create_default();
    if (err != ESP_OK)
        return err;

    err = nvs_init_interface();
    if (err != ESP_OK)
        return err;

    err = sync_firmware_version();
    if (err != ESP_OK)
        return err;

    err = mount_lfs();
    if (err != ESP_OK)
        return err;

    /* The widget templates travel inside the application image (so an OTA update carries them):
     * write the ones of the compiled widgets to template/ (only what changed), drop the others,
     * rebuild the catalogue index. Must run before init_ui(), which loads the widgets. */
    if (widget_templates_sync() != ESP_OK)
        ESP_LOGE(TAG, "widget_templates_sync failed: the widget catalogue may be incomplete");

    err = nvs_setup_state_read_all(&setup_state);
    if (err == ESP_ERR_NOT_FOUND || err == ESP_ERR_NVS_NOT_FOUND)
    {
        setup_state.magic_key = SETUP_MAGIC_KEY;
        setup_state.setup_status = -1;
        setup_state.network_status = -1;
        setup_state.screen_id = 0;
        setup_state.timestamp = 0;
        memcpy(setup_state.timezone, "NA", 3);
        nvs_setup_state_write_all(&setup_state);
        nvs_setup_state_write_magic_key();
    }

    device_info_t device_info;
    device_info_load(&device_info);
    // Si serial encore vide -> générer automatiquement
    if (strcmp(device_info.serial, "UNINITIALIZED") == 0)
    {
        uint8_t mac[6];
        esp_read_mac(mac, ESP_MAC_WIFI_STA);
        snprintf(device_info.serial, sizeof(device_info.serial),
                "S3-%02X%02X%02X%02X%02X%02X",
                mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

        snprintf(device_info.device_name, sizeof(device_info.device_name),
                "EKOS-%02X%02X%02X%02X%02X%02X",
                mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

        device_info_save(&device_info);
    }

    auth_config_t auth_config = {0};
    err = nvs_auth_config_load(&auth_config);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Failed to load auth config: %s", esp_err_to_name(err));
        return err;
    }

    return ESP_OK;
}

static esp_err_t sync_firmware_version(void)
{
    const esp_app_desc_t *app_desc = esp_app_get_description();
    if (app_desc == NULL)
    {
        ESP_LOGE(TAG, "Failed to read app description");
        return ESP_FAIL;
    }

    device_info_t device_info;
    device_info_load(&device_info);

    /* Always overwrite — ensures version is correct after OTA */
    strncpy(device_info.firmware_version,app_desc->version,sizeof(device_info.firmware_version) - 1);
    device_info.firmware_version[sizeof(device_info.firmware_version) - 1] = '\0';

    esp_err_t err = device_info_save(&device_info);
    if (err != ESP_OK)
        ESP_LOGE(TAG, "Failed to save firmware version to NVS: %s", esp_err_to_name(err));
    else
        ESP_LOGI(TAG, "Firmware version synced: %s", device_info.firmware_version);

    return err;
}
