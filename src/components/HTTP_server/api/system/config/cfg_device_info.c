#include "UI.h"
#include "data_provider.h"
#include "device_info.h"
#include "HTTP_server.h"
#include "cJSON.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "provider_manager.h"
#include <stdint.h>
#include <string.h>

static const char *TAG = "/api/system/config/device_info";

// Helper pour récupérer l’IP locale en string
static void get_local_ip(char *buffer, size_t len)
{
    esp_netif_ip_info_t ip_info;
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");

    if (netif && esp_netif_get_ip_info(netif, &ip_info) == ESP_OK)
    {
        snprintf(buffer, len, IPSTR, IP2STR(&ip_info.ip));
    }
    else
    {
        strncpy(buffer, "0.0.0.0", len);
    }
}

static int8_t get_battery_pct()
{
    float pct = 0.0f;
    const provider_data_t *data = NULL;

    esp_err_t err = provider_get("battery", &data);

    if (err != ESP_OK || data == NULL)
        return -1;

    if (data->status != PROVIDER_STATUS_OK)
        return -1;

    provider_data_get_float(data, "battery_pct",     &pct);
    return (int8_t)pct;
}

/* Last reading of the battery at rest (mV) and the state of USB power (PGOOD), from the same provider read as
 * the percentage. False when the provider has no measure (not compiled, ADC failed): the fields are then left out. */
static bool get_battery_mv_usb(int32_t *mv, bool *usb)
{
    const provider_data_t *data = NULL;
    if (provider_get("battery", &data) != ESP_OK || data == NULL || data->status != PROVIDER_STATUS_OK)
        return false;

    int32_t u = 0;
    if (provider_data_get_int(data, "battery_mv", mv) != ESP_OK)
        return false;
    if (provider_data_get_int(data, "battery_usb", &u) != ESP_OK)
        return false;
    *usb = (u != 0);
    return true;
}

esp_err_t device_info_get_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "Method: GET");

    device_info_t device_info;
    device_info_load(&device_info);

    char ip[16];
    get_local_ip(ip, sizeof(ip));

    uint64_t uptime_s = esp_timer_get_time() / 1000000ULL;

    cJSON *root = cJSON_CreateObject();
    if (!root) return httpd_resp_send_500(req);

    cJSON_AddStringToObject(root, "device_name", device_info.device_name);
    cJSON_AddStringToObject(root, "hostname", device_info.hostname);
    cJSON_AddStringToObject(root, "firmware_version", device_info.firmware_version);
    cJSON_AddStringToObject(root, "serial", device_info.serial);

    cJSON_AddStringToObject(root, "ip", ip);
    cJSON_AddNumberToObject(root, "uptime", uptime_s);
    cJSON_AddNumberToObject(root, "battery", get_battery_pct());

    /* Optional, API 0.7.0: absent when there is no measure (and on older firmware) */
    int32_t battery_mv;
    bool battery_usb;
    if (get_battery_mv_usb(&battery_mv, &battery_usb))
    {
        cJSON_AddNumberToObject(root, "battery_mv", battery_mv);
        cJSON_AddBoolToObject(root, "battery_usb", battery_usb);
    }

    cJSON_AddNumberToObject(root, "screen_count", MAX_SCREEN);
    cJSON_AddNumberToObject(root, "current_screen", get_main_display()->active_screen);

    /* Optional fields, added in API 0.6.0 (a firmware without them is an older one):
     * the contract version this firmware was built from (api/openapi.yaml info.version, see
     * api_version.cmake) and whether this variant drives the GT911 touch controller. */
    cJSON_AddStringToObject(root, "api_version", EKOS_API_VERSION);
#ifdef CONFIG_USE_GT911
    cJSON_AddBoolToObject(root, "touch", true);
#else
    cJSON_AddBoolToObject(root, "touch", false);
#endif

    /* cJSON_AddNumberToObject(root, "screen_width", lv_disp_get_hor_res(NULL)); */
    /* cJSON_AddNumberToObject(root, "screen_height", lv_disp_get_ver_res(NULL)); */

    char *json = cJSON_PrintUnformatted(root);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, strlen(json));

    cJSON_Delete(root);
    free(json);

    return ESP_OK;
}


esp_err_t device_info_patch_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "Method: PATCH");

    char *content = NULL;
    if (read_http_request_content(req, &content, HTTP_BODY_MAX_SMALL) != ESP_OK)
    {
        return ESP_FAIL;
    }

    cJSON *root = NULL;
    root = json_parse_limited(content);
    free(content);
    if (root == NULL)
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }

    esp_err_t err = ESP_OK;

    // hostname: 31 bytes at most (device_info_t holds 32 with the terminator), checked before anything is written, like the name
    cJSON *hostname = cJSON_GetObjectItem(root, "hostname");
    if (cJSON_IsString(hostname) && !http_hostname_check(hostname->valuestring))
    {
        cJSON_Delete(root);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "hostname must be at most 31 bytes");
        return ESP_FAIL;
    }

    // device_name: 1 to 31 bytes (device_info_t holds 32 with the terminator), checked before anything
    // is written; a longer name used to be stored and then read back as the default one.
    cJSON *device_name = cJSON_GetObjectItem(root, "device_name");
    if (device_name != NULL)
    {
        size_t name_len = cJSON_IsString(device_name) ? strlen(device_name->valuestring) : 0;
        if (name_len < 1 || name_len >= sizeof(((device_info_t *)0)->device_name))
        {
            cJSON_Delete(root);
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "device_name must be 1 to 31 bytes");
            return ESP_FAIL;
        }
        err = device_info_set_name(device_name->valuestring);
        if (err != ESP_OK)
            goto fail;
    }

    // hostname
    if (cJSON_IsString(hostname)) {
        err = device_info_set_hostname(hostname->valuestring);
        if (err != ESP_OK) 
            goto fail;
    }

    cJSON_Delete(root);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"status\":\"ok\"}");
    return ESP_OK;

fail:
    cJSON_Delete(root);
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "NVS error");
    return err;
}

