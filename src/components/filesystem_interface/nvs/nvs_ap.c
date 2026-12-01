#include "esp_log.h"
#include "filesystem_interface.h"
#include "nvs.h"
#include <string.h>

/* The password of the setup access point of this board (see ap_identity.c in the wifi component).
 * Namespace "ap_setup", key "password". It has a namespace of its own on purpose: the "network and
 * access" reset of the board (slice 2b) forgets "wifi_info" and the authentication, but a phone that
 * already joined the board must keep working, so only the factory reset may touch this one.
 * The value is never logged. */
#define AP_NVS_NAMESPACE    "ap_setup"
#define AP_NVS_KEY          "password"

/* Stores the password and commits it. */
esp_err_t nvs_ap_write_password(const char *password)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(AP_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK)
        return err;

    err = nvs_set_str(handle, AP_NVS_KEY, password);
    if (err == ESP_OK)
        err = nvs_commit(handle);

    nvs_close(handle);
    return err;
}

/* Reads the password into buf. ESP_ERR_NVS_NOT_FOUND when there is none (namespace or key missing),
 * ESP_ERR_NVS_INVALID_LENGTH when it does not fit in buf_size. */
esp_err_t nvs_ap_read_password(char *buf, size_t buf_size)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(AP_NVS_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK)
        return err;     /* ESP_ERR_NVS_NOT_FOUND: the namespace does not exist yet */

    size_t size = buf_size;
    err = nvs_get_str(handle, AP_NVS_KEY, buf, &size);

    nvs_close(handle);
    return err;
}

/* Removes the password (factory reset): the next opening of the setup access point draws a new one,
 * with the radio running (see ap_identity.c). A board that has none is already in that state. */
esp_err_t nvs_ap_erase_password(void)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(AP_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK)
        return err;

    err = nvs_erase_key(handle, AP_NVS_KEY);
    if (err == ESP_ERR_NVS_NOT_FOUND)
        err = ESP_OK;
    if (err == ESP_OK)
        err = nvs_commit(handle);

    nvs_close(handle);
    return err;
}
