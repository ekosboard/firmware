#include "config_session_store.h"

#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "CONFIG_SESSION";

#define CS_NVS_NAMESPACE    "config_mode"
#define CS_NVS_KEY_DISPLAY  "display"
#define CS_STORED_BUF       16      /* "screen" and "silent" are 6 bytes; a longer string is damaged */

config_session_display_t config_session_store_get(void)
{
    char buf[CS_STORED_BUF] = {0};
    nvs_handle_t h;

    esp_err_t err = nvs_open(CS_NVS_NAMESPACE, NVS_READONLY, &h);
    if (err != ESP_OK)
    {
        if (err != ESP_ERR_NVS_NOT_FOUND)
            ESP_LOGW(TAG, "nvs_open failed (%s): screen is used", esp_err_to_name(err));
        return CONFIG_SESSION_SCREEN;
    }

    size_t size = sizeof(buf);
    err = nvs_get_str(h, CS_NVS_KEY_DISPLAY, buf, &size);
    nvs_close(h);
    if (err == ESP_ERR_NVS_NOT_FOUND)
        return CONFIG_SESSION_SCREEN;
    if (err != ESP_OK)
    {
        ESP_LOGW(TAG, "the stored display is unreadable (%s): screen is used", esp_err_to_name(err));
        return CONFIG_SESSION_SCREEN;
    }

    config_session_display_t d = CONFIG_SESSION_SCREEN;
    if (!config_session_display_parse(buf, &d))
        ESP_LOGW(TAG, "the stored display is not a known value: screen is used");
    return d;
}

esp_err_t config_session_store_set(config_session_display_t d)
{
    if (d != CONFIG_SESSION_SCREEN && d != CONFIG_SESSION_SILENT)
        return ESP_ERR_INVALID_ARG;

    nvs_handle_t h;
    esp_err_t err = nvs_open(CS_NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK)
        return err;

    err = nvs_set_str(h, CS_NVS_KEY_DISPLAY, config_session_display_str(d));
    if (err == ESP_OK)
        err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK)
        ESP_LOGI(TAG, "display set: %s (applies to the next session)", config_session_display_str(d));
    return err;
}

esp_err_t config_session_store_erase(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(CS_NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK)
        return err;

    err = nvs_erase_all(h);     /* only our key: the namespace is ours */
    if (err == ESP_OK)
        err = nvs_commit(h);
    nvs_close(h);
    return err;
}
