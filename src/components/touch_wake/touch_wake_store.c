#include "touch_wake_store.h"

#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "TOUCH_WAKE";

#define TW_NVS_NAMESPACE    "touch_wake"
#define TW_NVS_KEY          "cfg"

esp_err_t touch_wake_store_load(touch_wake_cfg_t *cfg)
{
    if (cfg == NULL)
        return ESP_ERR_INVALID_ARG;
    touch_wake_cfg_default(cfg);

    nvs_handle_t h;
    esp_err_t err = nvs_open(TW_NVS_NAMESPACE, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND)
        return ESP_OK;                                  /* never set */
    if (err != ESP_OK)
    {
        ESP_LOGW(TAG, "nvs_open failed (%s): touch wake is off", esp_err_to_name(err));
        return err;
    }

    uint8_t blob[TOUCH_WAKE_BLOB_MAX];
    size_t size = sizeof(blob);
    err = nvs_get_blob(h, TW_NVS_KEY, blob, &size);
    nvs_close(h);
    if (err == ESP_ERR_NVS_NOT_FOUND)
        return ESP_OK;
    if (err == ESP_ERR_NVS_INVALID_LENGTH)              /* longer than any valid blob */
    {
        ESP_LOGW(TAG, "the stored setting is too long: touch wake is off");
        return ESP_ERR_INVALID_STATE;
    }
    if (err != ESP_OK)
    {
        ESP_LOGW(TAG, "the stored setting is unreadable (%s): touch wake is off", esp_err_to_name(err));
        return err;
    }
    if (!touch_wake_blob_decode(blob, size, cfg))
    {
        ESP_LOGW(TAG, "the stored setting is not usable (version or content): touch wake is off");
        return ESP_ERR_INVALID_STATE;
    }
    return ESP_OK;
}

esp_err_t touch_wake_store_save(const touch_wake_cfg_t *cfg)
{
    uint8_t blob[TOUCH_WAKE_BLOB_MAX];
    size_t len = touch_wake_blob_encode(cfg, blob, sizeof(blob));
    if (len == 0)
        return ESP_ERR_INVALID_ARG;

    nvs_handle_t h;
    esp_err_t err = nvs_open(TW_NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK)
        return err;
    err = nvs_set_blob(h, TW_NVS_KEY, blob, len);
    if (err == ESP_OK)
        err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK)
        ESP_LOGI(TAG, "touch wake %s, %u range(s)", cfg->enabled ? "on" : "off", (unsigned)cfg->count);
    return err;
}

esp_err_t touch_wake_store_erase(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(TW_NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK)
        return err;
    err = nvs_erase_all(h);                             /* only our key: the namespace is ours */
    if (err == ESP_OK)
        err = nvs_commit(h);
    nvs_close(h);
    return err;
}
