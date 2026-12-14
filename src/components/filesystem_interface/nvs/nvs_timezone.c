#include "timezone_config.h"

#include "esp_log.h"
#include "nvs.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *TAG = "TIMEZONE";

#define TZ_NVS_NAMESPACE    "timezone"
#define TZ_NVS_KEY_POSIX    "posix_tz"
#define TZ_NVS_KEY_IANA     "iana_tz"

static timezone_changed_cb_t s_changed_cb;

void timezone_config_set_changed_cb(timezone_changed_cb_t cb)
{
    s_changed_cb = cb;
}

static void use_default(char posix[TZ_POSIX_BUF], char iana[TZ_IANA_BUF])
{
    if (posix != NULL)
        strcpy(posix, TZ_DEFAULT_POSIX);
    if (iana != NULL)
        strcpy(iana, TZ_DEFAULT_IANA);
}

esp_err_t timezone_config_get(char posix[TZ_POSIX_BUF], char iana[TZ_IANA_BUF], bool *is_default)
{
    char p[TZ_POSIX_BUF] = {0};
    char i[TZ_IANA_BUF] = {0};
    bool stored = false;

    nvs_handle_t h;
    esp_err_t err = nvs_open(TZ_NVS_NAMESPACE, NVS_READONLY, &h);
    if (err == ESP_OK)
    {
        size_t size = sizeof(p);
        if (nvs_get_str(h, TZ_NVS_KEY_POSIX, p, &size) == ESP_OK)
        {
            if (tz_posix_check(p, NULL) == TZ_OK)
            {
                stored = true;
                size = sizeof(i);
                if (nvs_get_str(h, TZ_NVS_KEY_IANA, i, &size) != ESP_OK || !tz_iana_check(i))
                    i[0] = '\0';
            }
            else
            {
                ESP_LOGW(TAG, "the stored posix_tz is not a valid zone: the default is used");
            }
        }
        nvs_close(h);
    }
    else if (err != ESP_ERR_NVS_NOT_FOUND)
    {
        ESP_LOGW(TAG, "nvs_open failed (%s): the default is used", esp_err_to_name(err));
    }

    if (stored)
    {
        if (posix != NULL)
            strcpy(posix, p);
        if (iana != NULL)
            strcpy(iana, i);
    }
    else
    {
        use_default(posix, iana);
    }
    if (is_default != NULL)
        *is_default = !stored;
    return ESP_OK;
}

static void apply(const char *posix)
{
    setenv("TZ", posix, 1);
    tzset();
}

void timezone_config_apply(void)
{
    char posix[TZ_POSIX_BUF];
    bool is_default;
    timezone_config_get(posix, NULL, &is_default);
    apply(posix);
    ESP_LOGI(TAG, "timezone in use: %s (%s)", posix, is_default ? "default, none stored" : "stored");
}

esp_err_t timezone_config_set(const char *posix, const char *iana, tz_check_t *why)
{
    if (iana != NULL && iana[0] == '\0')
        iana = NULL;

    tz_check_t r = tz_posix_check(posix, NULL);
    if (why != NULL)
        *why = r;
    if (r != TZ_OK)
        return ESP_ERR_INVALID_ARG;
    if (iana != NULL && !tz_iana_check(iana))
    {
        if (why != NULL)
            *why = TZ_ERR_IANA;
        return ESP_ERR_INVALID_ARG;
    }

    nvs_handle_t h;
    esp_err_t err = nvs_open(TZ_NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK)
        return err;

    err = nvs_set_str(h, TZ_NVS_KEY_POSIX, posix);
    if (err == ESP_OK)
    {
        if (iana != NULL)
        {
            err = nvs_set_str(h, TZ_NVS_KEY_IANA, iana);
        }
        else
        {
            err = nvs_erase_key(h, TZ_NVS_KEY_IANA);
            if (err == ESP_ERR_NVS_NOT_FOUND)
                err = ESP_OK;
        }
    }
    if (err == ESP_OK)
        err = nvs_commit(h);    /* both keys land together or not at all */
    nvs_close(h);
    if (err != ESP_OK)
        return err;

    apply(posix);
    ESP_LOGI(TAG, "timezone set: %s (label %s)", posix, iana != NULL ? iana : "none");

    if (s_changed_cb != NULL)
        s_changed_cb();
    return ESP_OK;
}

esp_err_t timezone_config_erase(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(TZ_NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK)
        return err;

    err = nvs_erase_all(h);     /* only our two keys: the namespace is ours */
    if (err == ESP_OK)
        err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK)
        apply(TZ_DEFAULT_POSIX);
    return err;
}
