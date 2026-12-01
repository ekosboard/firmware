#include "ap_identity.h"

#include <string.h>
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "filesystem_interface.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "wifi.h"

static const char *TAG = "ap_identity";

static void wipe(void *p, size_t len)
{
    volatile uint8_t *v = p;
    while (len--)
        *v++ = 0;
}

/* Draws a password and stores it. On return password holds the new one; *persisted tells whether it is
 * in NVS (written, then read back and compared). */
static esp_err_t create_password(char password[AP_PASSWORD_LEN + 1], bool *persisted)
{
    *persisted = false;

    /* esp_random() is only a true random source while Wi-Fi or Bluetooth is running (see esp_random.h).
     * The access point is opened after the station is started, which runs the radio: wait a moment for
     * the start event, never draw before. */
    for (int waited_ms = 0; !wifi_sta_is_started(); waited_ms += 50)
    {
        if (waited_ms >= 2000)
        {
            ESP_LOGE(TAG, "the radio is not running: no password drawn (esp_random() would not be a true random source)");
            return ESP_ERR_INVALID_STATE;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    if (!ap_password_generate(password, esp_fill_random))
    {
        ESP_LOGE(TAG, "the random source gave no usable byte");
        return ESP_FAIL;
    }

    char back[AP_PASSWORD_LEN + 2];
    esp_err_t err = nvs_ap_write_password(password);
    if (err == ESP_OK)
        err = nvs_ap_read_password(back, sizeof(back));
    if (err == ESP_OK && strcmp(back, password) == 0)
    {
        *persisted = true;
        ESP_LOGI(TAG, "new setup password drawn, stored in NVS and read back (%d characters)", AP_PASSWORD_LEN);
    }
    else
    {
        ESP_LOGE(TAG, "the new setup password could not be stored in NVS (%s): it is good for this opening only",
                err == ESP_OK ? "read back differs" : esp_err_to_name(err));
    }
    wipe(back, sizeof(back));
    return ESP_OK;
}

static void fill_derived(ap_identity_t *id)
{
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);    /* the station base MAC, not the AP one (one octet more) */
    ap_ssid_from_mac(mac, id->ssid);

    if (ap_qr_payload(id->qr, sizeof(id->qr), id->ssid, id->password) < 0)
        id->qr[0] = '\0';
}

esp_err_t ap_identity_get(ap_identity_t *id)
{
    memset(id, 0, sizeof(*id));

    esp_err_t err = nvs_ap_read_password(id->password, sizeof(id->password));
    if (err == ESP_OK && ap_password_is_valid(id->password))
    {
        id->persisted = true;
        ESP_LOGI(TAG, "setup password read from NVS (%d characters)", AP_PASSWORD_LEN);
    }
    else
    {
        if (err == ESP_OK)
            ESP_LOGW(TAG, "the stored setup password is not one of ours (wrong length or characters): drawing a new one");
        else if (err == ESP_ERR_NVS_NOT_FOUND)
            ESP_LOGI(TAG, "no setup password stored yet: drawing one");
        else
            ESP_LOGW(TAG, "setup password not readable (%s): drawing a new one", esp_err_to_name(err));

        err = create_password(id->password, &id->persisted);
        if (err != ESP_OK)
        {
            ap_identity_wipe(id);
            return err;
        }
    }

    fill_derived(id);
    ESP_LOGI(TAG, "setup network: %s", id->ssid);
    return ESP_OK;
}

esp_err_t ap_identity_regenerate(void)
{
    char password[AP_PASSWORD_LEN + 1];
    bool persisted;
    esp_err_t err = create_password(password, &persisted);
    wipe(password, sizeof(password));
    if (err != ESP_OK)
        return err;
    return persisted ? ESP_OK : ESP_FAIL;
}

void ap_identity_wipe(ap_identity_t *id)
{
    wipe(id, sizeof(*id));
}
