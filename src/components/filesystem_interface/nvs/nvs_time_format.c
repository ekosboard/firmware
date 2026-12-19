#include "time_format_store.h"

#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "TIME_FORMAT";

#define TF_NVS_NAMESPACE    "time_format"
#define TF_NVS_KEY_FORMAT   "format"
#define TF_STORED_BUF       16      /* "24h" and "12h" are 3 bytes; a longer string is damaged */

static time_format_changed_cb_t s_changed_cb;

void time_format_store_set_changed_cb(time_format_changed_cb_t cb)
{
    s_changed_cb = cb;
}

time_format_t time_format_store_get(void)
{
    char buf[TF_STORED_BUF] = {0};
    nvs_handle_t h;

    esp_err_t err = nvs_open(TF_NVS_NAMESPACE, NVS_READONLY, &h);
    if (err != ESP_OK)
    {
        if (err != ESP_ERR_NVS_NOT_FOUND)
            ESP_LOGW(TAG, "nvs_open failed (%s): 24h is used", esp_err_to_name(err));
        return TIME_FORMAT_24H;
    }

    size_t size = sizeof(buf);
    err = nvs_get_str(h, TF_NVS_KEY_FORMAT, buf, &size);
    nvs_close(h);
    if (err == ESP_ERR_NVS_NOT_FOUND)
        return TIME_FORMAT_24H;
    if (err != ESP_OK)
    {
        ESP_LOGW(TAG, "the stored format is unreadable (%s): 24h is used", esp_err_to_name(err));
        return TIME_FORMAT_24H;
    }

    time_format_t f = TIME_FORMAT_24H;
    if (!time_format_parse(buf, &f))
        ESP_LOGW(TAG, "the stored format is not a known value: 24h is used");
    return f;
}

void time_format_store_load(void)
{
    time_format_t f = time_format_store_get();
    time_format_set_current(f);
    ESP_LOGI(TAG, "time format in use: %s", time_format_str(f));
}

esp_err_t time_format_store_set(time_format_t f)
{
    if (f != TIME_FORMAT_24H && f != TIME_FORMAT_12H)
        return ESP_ERR_INVALID_ARG;

    nvs_handle_t h;
    esp_err_t err = nvs_open(TF_NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK)
        return err;

    err = nvs_set_str(h, TF_NVS_KEY_FORMAT, time_format_str(f));
    if (err == ESP_OK)
        err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK)
        return err;

    time_format_set_current(f);
    ESP_LOGI(TAG, "time format set: %s", time_format_str(f));
    if (s_changed_cb != NULL)
        s_changed_cb();
    return ESP_OK;
}

esp_err_t time_format_store_erase(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(TF_NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK)
        return err;

    err = nvs_erase_all(h);     /* only our key: the namespace is ours */
    if (err == ESP_OK)
        err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK)
        time_format_set_current(TIME_FORMAT_24H);
    return err;
}
