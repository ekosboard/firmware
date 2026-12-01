#include "esp_log.h"
#include "filesystem_interface.h"
#include "nvs.h"

/* Storage side of the resets of the board (main/board_reset.c): the marker that says a reset was confirmed
 * and is not finished yet, and the namespaces that hold a copy of the user's Wi-Fi network.
 *
 * The marker lives in a namespace of its own, "board_reset": key "pending" (1 = network and access,
 * 2 = factory) and key "tries" (how many boots started to finish it, so that a failure that never goes
 * away cannot erase the user's data at every boot for ever). It is written FIRST and cleared LAST, which
 * is what makes a reset safe against a power cut: the erase is redone at the next boot until it ends. */
#define RESET_NVS_NAMESPACE     "board_reset"
#define RESET_NVS_KEY_PENDING   "pending"
#define RESET_NVS_KEY_TRIES     "tries"

/* Namespaces that contain the Wi-Fi network of the user. "wifi_info" is ours (nvs_wifi.c); "nvs.net80211"
 * is the Wi-Fi driver's own cache (CONFIG_ESP_WIFI_NVS_ENABLED): esp_wifi_set_config() keeps a copy of the
 * station SSID and password there (keys "sta.ssid", "sta.pswd", ...). */
#define WIFI_NVS_NAMESPACE      "wifi_info"
#define WIFI_DRIVER_NVS_NAMESPACE "nvs.net80211"

static const char *TAG = "nvs_reset";

/* Writes the marker: level (1 or 2), tries = 0. */
esp_err_t nvs_reset_marker_write(uint8_t level)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(RESET_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK)
        return err;

    err = nvs_set_u8(handle, RESET_NVS_KEY_TRIES, 0);
    if (err == ESP_OK)
        err = nvs_set_u8(handle, RESET_NVS_KEY_PENDING, level);
    if (err == ESP_OK)
        err = nvs_commit(handle);

    nvs_close(handle);
    return err;
}

/* Reads the marker. ESP_ERR_NVS_NOT_FOUND: no reset is pending (the normal case). */
esp_err_t nvs_reset_marker_read(uint8_t *level, uint8_t *tries)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(RESET_NVS_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK)
        return err;     /* ESP_ERR_NVS_NOT_FOUND: the namespace does not exist */

    err = nvs_get_u8(handle, RESET_NVS_KEY_PENDING, level);
    if (err == ESP_OK)
    {
        if (nvs_get_u8(handle, RESET_NVS_KEY_TRIES, tries) != ESP_OK)
            *tries = 0;
    }

    nvs_close(handle);
    return err;
}

/* One more boot started to finish the reset. */
esp_err_t nvs_reset_marker_set_tries(uint8_t tries)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(RESET_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK)
        return err;

    err = nvs_set_u8(handle, RESET_NVS_KEY_TRIES, tries);
    if (err == ESP_OK)
        err = nvs_commit(handle);

    nvs_close(handle);
    return err;
}

/* The reset is over (or given up): no marker any more. */
esp_err_t nvs_reset_marker_clear(void)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(RESET_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK)
        return err;

    err = nvs_erase_all(handle);
    if (err == ESP_OK)
        err = nvs_commit(handle);

    nvs_close(handle);
    return err;
}

/* Empties a namespace; one that does not exist is already empty (and is not created). */
static esp_err_t erase_namespace(const char *name)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(name, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND)
        return ESP_OK;
    if (err != ESP_OK)
        return err;
    nvs_close(handle);

    err = nvs_open(name, NVS_READWRITE, &handle);
    if (err != ESP_OK)
        return err;

    err = nvs_erase_all(handle);
    if (err == ESP_OK)
        err = nvs_commit(handle);

    nvs_close(handle);
    return err;
}

/* Forgets the Wi-Fi network of the user: the SSID and password the firmware stores, and the copy the Wi-Fi
 * driver keeps. Must run while the Wi-Fi driver is not initialised (it would rewrite its cache). */
esp_err_t nvs_wifi_forget_network(void)
{
    esp_err_t err_ours = erase_namespace(WIFI_NVS_NAMESPACE);
    esp_err_t err_driver = erase_namespace(WIFI_DRIVER_NVS_NAMESPACE);

    if (err_ours != ESP_OK)
        ESP_LOGE(TAG, "could not erase " WIFI_NVS_NAMESPACE ": %s", esp_err_to_name(err_ours));
    if (err_driver != ESP_OK)
        ESP_LOGE(TAG, "could not erase " WIFI_DRIVER_NVS_NAMESPACE ": %s", esp_err_to_name(err_driver));

    return (err_ours != ESP_OK) ? err_ours : err_driver;
}
