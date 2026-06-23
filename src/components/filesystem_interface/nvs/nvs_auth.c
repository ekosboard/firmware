#include "nvs_auth.h"
#include "esp_log.h"
#include "esp_random.h"
#include "nvs.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "nvs_auth";
static const char *NAMESPACE = "auth";

/* Generates a 16-char hex token from 2x esp_random() into dst (must be >= 17 bytes) */
static void generate_token(char *dst)
{
    uint32_t rnd[2];
    for (int i = 0; i < 2; i++)
        rnd[i] = esp_random();
    snprintf(dst, 33, "%08" PRIx32 "%08" PRIx32, rnd[0], rnd[1]);
}

void nvs_auth_config_set_defaults(auth_config_t *cfg)
{
    cfg->mode = AUTH_MODE_DISABLED;
    generate_token(cfg->token);
}

esp_err_t nvs_auth_config_load(auth_config_t *cfg)
{
    nvs_handle_t handle;
    esp_err_t    err;

    err = nvs_open(NAMESPACE, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND)
    {
        ESP_LOGW(TAG, "No auth namespace found, loading defaults");
        nvs_auth_config_set_defaults(cfg);
        return nvs_auth_config_save(cfg);
    }
    else if (err != ESP_OK)
    {
        return err;
    }

    uint8_t mode = 0;
    err = nvs_get_u8(handle, "mode", &mode);
    if (err != ESP_OK)
    {
        cfg->mode = AUTH_MODE_DISABLED;
        goto cleanup;
    }
    cfg->mode = (auth_mode_t)mode;

    size_t size = sizeof(cfg->token);
    err = nvs_get_str(handle, "token", cfg->token, &size);
    if (err != ESP_OK)
    {
        generate_token(cfg->token);
        goto cleanup;
    }

cleanup:
    nvs_close(handle);
    return err;
}

esp_err_t nvs_auth_config_save(const auth_config_t *cfg)
{
    nvs_handle_t handle;
    esp_err_t    err;

    err = nvs_open(NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK)
        return err;

    err = nvs_set_u8(handle, "mode", (uint8_t)cfg->mode);
    if (err != ESP_OK)
        goto cleanup;

    err = nvs_set_str(handle, "token", cfg->token);
    if (err != ESP_OK)
        goto cleanup;

    err = nvs_commit(handle);

cleanup:
    nvs_close(handle);
    return err;
}

esp_err_t nvs_auth_config_get_mode(auth_mode_t *mode)
{
    nvs_handle_t handle;
    esp_err_t    err;

    err = nvs_open(NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK)
        return err;

    uint8_t val = 0;
    err = nvs_get_u8(handle, "mode", &val);
    if (err == ESP_OK)
        *mode = (auth_mode_t)val;

    nvs_close(handle);
    return err;
}

esp_err_t nvs_auth_config_set_mode(auth_mode_t mode)
{
    nvs_handle_t handle;
    esp_err_t    err;

    err = nvs_open(NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK)
        return err;

    err = nvs_set_u8(handle, "mode", (uint8_t)mode);
    if (err != ESP_OK)
        goto cleanup;

    err = nvs_commit(handle);

cleanup:
    nvs_close(handle);
    return err;
}

esp_err_t nvs_auth_config_get_token(char *buff, size_t len)
{
    nvs_handle_t handle;
    esp_err_t    err;

    err = nvs_open(NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK)
        return err;

    err = nvs_get_str(handle, "token", buff, &len);

    nvs_close(handle);
    return err;
}

esp_err_t nvs_auth_config_set_token(const char *token)
{
    nvs_handle_t handle;
    esp_err_t    err;

    err = nvs_open(NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK)
        return err;

    err = nvs_set_str(handle, "token", token);
    if (err != ESP_OK)
        goto cleanup;

    err = nvs_commit(handle);

cleanup:
    nvs_close(handle);
    return err;
}

esp_err_t nvs_auth_config_regenerate_token(void)
{
    char new_token[65];
    generate_token(new_token);
    return nvs_auth_config_set_token(new_token);
}
