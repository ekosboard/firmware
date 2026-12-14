#include "wifi.h"
#include "EPD.h"
#include "ap_identity.h"

static const char *TAG = "wifi AP_mode";

static bool s_ap_open = false;

bool wifi_ap_is_open(void)
{
    return s_ap_open;
}

void wifi_ap_driver_stopped(void)
{
    s_ap_open = false;
}

/* The access point of this board: its own SSID and password, WPA2-PSK, the usual channel and client count. */
static esp_err_t apply_ap_config(const ap_identity_t *id)
{
    wifi_config_t wifi_config = {
        .ap = {
            .channel = WIFI_AP_CHANNEL,
            .max_connection = WIFI_AP_MAX_STA_CONN,
            .authmode = WIFI_AUTH_WPA2_PSK,
            .pmf_cfg = {
                    .required = true,
            },
        },
    };
    wifi_config.ap.ssid_len = strlen(id->ssid);
    memcpy(wifi_config.ap.ssid, id->ssid, wifi_config.ap.ssid_len);
    memcpy(wifi_config.ap.password, id->password, strlen(id->password));

    esp_err_t err = esp_wifi_set_config(WIFI_IF_AP, &wifi_config);
    memset(&wifi_config, 0, sizeof(wifi_config));
    return err;
}

/* The setup flow has two pages (design spec 3.2 and 3.3): 1/2 "Get the app", 2/2 the access point to join. */
static esp_err_t ap_open(bool get_app_first)
{
    /* First: the station may be in the middle of an attempt, its disconnection event must find the hold. */
    wifi_event_hold_sta(true);

    ap_identity_t id;
    esp_err_t err = ap_identity_get(&id);
    if (err != ESP_OK)
    {
        wifi_event_hold_sta(false);
        ESP_LOGE(TAG, "no setup identity, the access point is not opened: %s", esp_err_to_name(err));
        return err;
    }

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(apply_ap_config(&id));

    /* Drops an attempt in progress (nothing to drop is not an error). What it had already ended with, a
     * failure for instance, stays in wifi_link and is what GET /wifi/status reports. */
    esp_wifi_disconnect();
    wifi_link_attempt_cancelled();

    ESP_LOGW(TAG, "setup access point open: %s, WPA2, channel %d", id.ssid, WIFI_AP_CHANNEL);

    if (get_app_first)
        draw_screen_get_app();
    else
        draw_screen_wifi_pairing(id.ssid, id.password, id.qr);
    epd_wait_flush_complete(pdMS_TO_TICKS(10000));

    ap_identity_wipe(&id);
    s_ap_open = true;
    return ESP_OK;
}

/* Opened by a press on a switch (CONFIG_BEGIN_ISR): the user has the app, page 2 (the network) first. */
esp_err_t wifi_ap_open(void)
{
    return ap_open(false);
}

/* A short press on a switch turns the page while the setup screens are up: 1/2 to 2/2 and back. Returns true when
 * the press was taken (the screen changed, or the setup is open and the page is being drawn), false when it is not
 * for the setup (no access point, or another screen on the display): the press goes on to its usual use. */
bool wifi_ap_flip_setup_page(void)
{
    if (!s_ap_open)
        return false;

    ui_system_kind_t kind = ui_system_screen_shown();
    if (kind == UI_SYS_GET_APP)
    {
        ap_identity_t id;
        if (ap_identity_get(&id) != ESP_OK)
            return true;
        draw_screen_wifi_pairing(id.ssid, id.password, id.qr);
        epd_wait_flush_complete(pdMS_TO_TICKS(10000));
        ap_identity_wipe(&id);
        return true;
    }
    if (kind == UI_SYS_PAIRING)
    {
        draw_screen_get_app();
        epd_wait_flush_complete(pdMS_TO_TICKS(10000));
        return true;
    }
    return false;
}

void wifi_start_ap(void)
{
    /* The station is started idle: with a saved (and wrong) network it would otherwise scan and retry
     * while the user is joining the access point. */
    wifi_event_hold_sta(true);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());

    /* The radio runs now: the password can be drawn, if the board has none yet. */
    /* The first boot: the user may not have the app yet, so page 1/2 ("Get the app") comes first */
    if (ap_open(true) != ESP_OK)
        ESP_LOGE(TAG, "this board has no setup network");

    start_mdns_service();
}

void wifi_stop_ap(void)
{
    if (!s_ap_open)
        return;
    s_ap_open = false;

    /* Station only: the access point goes down, a station that is connected stays connected. */
    esp_wifi_set_mode(WIFI_MODE_STA);
    wifi_event_hold_sta(false);

    wifi_link_info_t link;
    wifi_link_get(&link);
    if (link.state == WIFI_LINK_IDLE || link.state == WIFI_LINK_FAILED)
    {
        /* Not joined: the normal cycle that follows tries the saved network, like at any timer wake. */
        if (wifi_init_sta() == ESP_OK)
        {
            xEventGroupClearBits(s_wifi_event_group, WIFI_STA_CONNECTED_BIT | WIFI_STA_FAIL_BIT);
            wifi_event_reset_retry();
            wifi_link_attempt_begin();
            esp_wifi_connect();
            ESP_LOGI(TAG, "setup window over: trying the saved network again");
        }
    }
    ESP_LOGI(TAG, "setup access point closed");
}
