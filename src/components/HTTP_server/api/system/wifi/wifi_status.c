#include "API_system.h"
#include "HTTP_server.h"
#include "cJSON.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "http_parser.h"
#include "wifi_link.h"

static const char *TAG = "api/system/wifi/status";

/* Handles an HTTP GET request for the state of the Wi-Fi station (API 0.7.0). */
/* `state` is idle | connecting | connected | failed; `reason` and `reason_code` come with `failed`, */
/* `ip` and `rssi` with `connected`. `status: "ok"` stays for clients of the older stub. */
esp_err_t       wifi_status_get_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "GET");

    wifi_link_info_t link;
    wifi_link_get(&link);

    char ssid[WIFI_STA_SSID_MAX_LEN];
    wifi_link_get_ssid(ssid, sizeof(ssid));

    cJSON *root = cJSON_CreateObject();
    if (root == NULL)
        return httpd_resp_send_500(req);

    cJSON_AddStringToObject(root, "status", "ok");
    cJSON_AddStringToObject(root, "state", wifi_link_state_str(link.state));
    cJSON_AddBoolToObject(root, "connected", link.state == WIFI_LINK_CONNECTED);
    if (ssid[0] != '\0')
        cJSON_AddStringToObject(root, "ssid", ssid);

    if (link.state == WIFI_LINK_CONNECTED)
    {
        esp_netif_ip_info_t ip_info;
        esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
        if (netif != NULL && esp_netif_get_ip_info(netif, &ip_info) == ESP_OK)
        {
            char ip[16];
            snprintf(ip, sizeof(ip), IPSTR, IP2STR(&ip_info.ip));
            cJSON_AddStringToObject(root, "ip", ip);
        }

        wifi_ap_record_t ap_info;
        if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK)
            cJSON_AddNumberToObject(root, "rssi", ap_info.rssi);
    }
    else if (link.state == WIFI_LINK_FAILED)
    {
        cJSON_AddStringToObject(root, "reason", wifi_link_reason_str(link.reason));
        if (link.reason_code != 0)
            cJSON_AddNumberToObject(root, "reason_code", link.reason_code);
    }

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (json == NULL)
        return httpd_resp_send_500(req);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, json);
    free(json);
    return ESP_OK;
}

const httpd_uri_t wifi_status = {
    .uri        = "/api/system/wifi/status",
    .method     = HTTP_GET,
    .handler    = wifi_status_get_handler,
    .user_ctx   = NULL
};

void            register_wifi_status_uri(httpd_handle_t server)
{
    httpd_register_uri_handler(server, &wifi_status);
}

void            unregister_wifi_status_uri(httpd_handle_t server)
{
    httpd_unregister_uri_handler(server, wifi_status.uri, HTTP_GET);
}
