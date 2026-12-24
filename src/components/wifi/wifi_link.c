#include "wifi.h"
#include "wifi_link.h"
#include "esp_timer.h"

static const char *TAG = "wifi_link";

static portMUX_TYPE         s_lock = portMUX_INITIALIZER_UNLOCKED;
static wifi_link_state_t    s_state = WIFI_LINK_IDLE;
static wifi_link_reason_t   s_reason = WIFI_LINK_REASON_NONE;
static int                  s_reason_code = 0;
static int                  s_auth_fail_code = 0;   /* first authentication-class code of the attempt, 0 = none */
static bool                 s_associated = false;
static bool                 s_api_connect = false;
static esp_timer_handle_t   s_watchdog = NULL;

/* Reason of ESP-IDF (wifi_err_reason_t) -> the small enum of the API. Seen on the board (2026-11-30):
 * - wrong password on the WPA3 (SAE) home network: 202 (AUTH_FAIL) and 205 (CONNECTION_FAIL) alternate;
 * - wrong password on a phone hotspot: 202 and 205, or (link up, handshake refused) 2 (AUTH_EXPIRE) and 205;
 * - network absent: 201 (NO_AP_FOUND) every time.
 * 205 alone says nothing (it is the filler between attempts), hence the "first authentication-class code"
 * rule of reason_of_failure(). The 4-way handshake codes (15, 204), BEACON_TIMEOUT and the rest come from
 * the ESP-IDF header and were not observed. */
wifi_link_reason_t wifi_link_map_reason(int reason_code)
{
    switch (reason_code)
    {
        case WIFI_REASON_NO_AP_FOUND:
        case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
        case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
        case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
            return WIFI_LINK_REASON_NETWORK_NOT_FOUND;

        case WIFI_REASON_AUTH_FAIL:
        case WIFI_REASON_AUTH_EXPIRE:
        case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_MIC_FAILURE:
            return WIFI_LINK_REASON_WRONG_PASSWORD;

        case WIFI_REASON_BEACON_TIMEOUT:
            return WIFI_LINK_REASON_TIMEOUT;

        default:
            return WIFI_LINK_REASON_OTHER;
    }
}

const char *wifi_link_state_str(wifi_link_state_t state)
{
    switch (state)
    {
        case WIFI_LINK_CONNECTING:  return "connecting";
        case WIFI_LINK_CONNECTED:   return "connected";
        case WIFI_LINK_FAILED:      return "failed";
        case WIFI_LINK_IDLE:
        default:                    return "idle";
    }
}

const char *wifi_link_reason_str(wifi_link_reason_t reason)
{
    switch (reason)
    {
        case WIFI_LINK_REASON_WRONG_PASSWORD:   return "wrong_password";
        case WIFI_LINK_REASON_NETWORK_NOT_FOUND:return "network_not_found";
        case WIFI_LINK_REASON_TIMEOUT:          return "timeout";
        case WIFI_LINK_REASON_NO_IP:            return "no_ip";
        case WIFI_LINK_REASON_OTHER:            return "other";
        case WIFI_LINK_REASON_NONE:
        default:                                return "";
    }
}

/* What a failed attempt says when it ends by itself (retries exhausted) or by the watchdog. To be called
 * with s_lock held. A refusal of the credentials is not always the last event: with a wrong password
 * on a WPA3 (SAE) network the events alternate AUTH_FAIL (202) and CONNECTION_FAIL (205), seen on the
 * board, so one authentication-class code during the attempt is enough, and it is the code reported. */
static wifi_link_reason_t reason_of_failure(void)
{
    if (s_associated)
        return WIFI_LINK_REASON_NO_IP;
    if (s_auth_fail_code != 0)
    {
        s_reason_code = s_auth_fail_code;
        return WIFI_LINK_REASON_WRONG_PASSWORD;
    }
    if (s_reason_code != 0)
        return wifi_link_map_reason(s_reason_code);
    return WIFI_LINK_REASON_TIMEOUT;
}

/* The attempt asked by PUT /wifi/connect ends. A success is recorded in the stored network status
 * (what wifi_start_sta() does after waiting for the result, now that nobody waits). A failure is NOT:
 * network_status says "this board has joined a network once", and a failed attempt must not turn a
 * configured board into one that opens its setup access point by itself at the next boot (O4: that
 * access point opens on a user gesture only). A board that was never configured is not STA_CONNECTED
 * either, so it still opens it at its first boot. */
static void api_connect_done(bool ok)
{
    bool pending;
    taskENTER_CRITICAL(&s_lock);
    pending = s_api_connect;
    s_api_connect = false;
    taskEXIT_CRITICAL(&s_lock);

    if (pending && ok)
        nvs_setup_state_write_network_status(STA_CONNECTED);
}

static void watchdog_cb(void *arg)
{
    bool expired = false;
    int code;
    wifi_link_reason_t reason;

    taskENTER_CRITICAL(&s_lock);
    if (s_state == WIFI_LINK_CONNECTING)
    {
        s_state = WIFI_LINK_FAILED;
        s_reason = reason_of_failure();
        reason = s_reason;
        code = s_reason_code;
        expired = true;
    }
    taskEXIT_CRITICAL(&s_lock);

    if (!expired)
        return;

    ESP_LOGW(TAG, "attempt not finished after %d ms: failed (%s, code %d)",
            WIFI_LINK_ATTEMPT_TIMEOUT_MS, wifi_link_reason_str(reason), code);
    api_connect_done(false);
    /* Releases whoever waits for the result (boot, update manager, wifi_start_sta()). */
    xEventGroupSetBits(s_wifi_event_group, WIFI_STA_FAIL_BIT);
    wifi_rejoin_note_failed();      /* only arms a timer, and only while a configuration window is open */
}

void wifi_link_init(void)
{
    if (s_watchdog != NULL)
        return;

    const esp_timer_create_args_t args = {
        .callback = watchdog_cb,
        .name = "wifi_link",
    };
    if (esp_timer_create(&args, &s_watchdog) != ESP_OK)
    {
        s_watchdog = NULL;
        ESP_LOGE(TAG, "watchdog not created: an attempt that never ends will not be reported");
    }
}

static void watchdog_stop(void)
{
    if (s_watchdog != NULL)
        esp_timer_stop(s_watchdog);
}

void wifi_link_attempt_begin(void)
{
    taskENTER_CRITICAL(&s_lock);
    s_state = WIFI_LINK_CONNECTING;
    s_reason = WIFI_LINK_REASON_NONE;
    s_reason_code = 0;
    s_auth_fail_code = 0;
    s_associated = false;
    taskEXIT_CRITICAL(&s_lock);

    if (s_watchdog != NULL)
    {
        esp_timer_stop(s_watchdog);
        esp_timer_start_once(s_watchdog, (uint64_t)WIFI_LINK_ATTEMPT_TIMEOUT_MS * 1000ULL);
    }
}

void wifi_link_note_associated(void)
{
    taskENTER_CRITICAL(&s_lock);
    s_associated = true;
    taskEXIT_CRITICAL(&s_lock);
}

void wifi_link_note_disconnect(int reason_code)
{
    bool lost_link = false;

    taskENTER_CRITICAL(&s_lock);
    if (s_state != WIFI_LINK_FAILED)    /* the code of the failure stays what the API reports */
    {
        s_reason_code = reason_code;
        if (s_auth_fail_code == 0 && wifi_link_map_reason(reason_code) == WIFI_LINK_REASON_WRONG_PASSWORD)
            s_auth_fail_code = reason_code;
    }
    s_associated = false;
    if (s_state == WIFI_LINK_CONNECTED)
    {
        /* A link that was up is lost: the handler retries, like for a first attempt. */
        s_state = WIFI_LINK_CONNECTING;
        s_reason = WIFI_LINK_REASON_NONE;
        s_auth_fail_code = 0;
        lost_link = true;
    }
    taskEXIT_CRITICAL(&s_lock);

    if (lost_link && s_watchdog != NULL)
    {
        esp_timer_stop(s_watchdog);
        esp_timer_start_once(s_watchdog, (uint64_t)WIFI_LINK_ATTEMPT_TIMEOUT_MS * 1000ULL);
    }
}

void wifi_link_attempt_failed(void)
{
    taskENTER_CRITICAL(&s_lock);
    s_state = WIFI_LINK_FAILED;
    s_reason = reason_of_failure();
    taskEXIT_CRITICAL(&s_lock);

    watchdog_stop();
    api_connect_done(false);
}

void wifi_link_connected(void)
{
    taskENTER_CRITICAL(&s_lock);
    s_state = WIFI_LINK_CONNECTED;
    s_reason = WIFI_LINK_REASON_NONE;
    s_associated = true;
    taskEXIT_CRITICAL(&s_lock);

    watchdog_stop();
    api_connect_done(true);
}

void wifi_link_stopped(void)
{
    ESP_LOGI(TAG, "station stopped");
    taskENTER_CRITICAL(&s_lock);
    s_state = WIFI_LINK_IDLE;
    s_reason = WIFI_LINK_REASON_NONE;
    s_reason_code = 0;
    s_auth_fail_code = 0;
    s_associated = false;
    taskEXIT_CRITICAL(&s_lock);

    watchdog_stop();
}

void wifi_link_attempt_cancelled(void)
{
    /* An attempt in progress is dropped (the setup access point opens): nothing failed, so no reason
     * either. A failure or a success already recorded stays. */
    taskENTER_CRITICAL(&s_lock);
    if (s_state == WIFI_LINK_CONNECTING)
    {
        s_state = WIFI_LINK_IDLE;
        s_reason = WIFI_LINK_REASON_NONE;
        s_reason_code = 0;
        s_auth_fail_code = 0;
        s_associated = false;
    }
    s_api_connect = false;
    taskEXIT_CRITICAL(&s_lock);

    watchdog_stop();
}

void wifi_link_api_connect_requested(void)
{
    taskENTER_CRITICAL(&s_lock);
    s_api_connect = true;
    taskEXIT_CRITICAL(&s_lock);
}

void wifi_link_api_connect_already_connected(void)
{
    taskENTER_CRITICAL(&s_lock);
    s_api_connect = true;
    taskEXIT_CRITICAL(&s_lock);
    api_connect_done(true);
}

void wifi_link_get(wifi_link_info_t *out)
{
    taskENTER_CRITICAL(&s_lock);
    out->state = s_state;
    out->reason = s_reason;
    out->reason_code = s_reason_code;
    taskEXIT_CRITICAL(&s_lock);
}

void wifi_link_get_ssid(char *buf, size_t len)
{
    if (buf == NULL || len == 0)
        return;
    buf[0] = '\0';

    wifi_config_t config;
    if (esp_wifi_get_config(WIFI_IF_STA, &config) == ESP_OK && config.sta.ssid[0] != '\0')
    {
        snprintf(buf, len, "%.32s", (const char *)config.sta.ssid);
        memset(&config, 0, sizeof(config));
        return;
    }

    /* The driver is stopped or has no configuration: the saved network. The password is read
     * with it (one NVS call) and wiped at once. */
    char ssid[WIFI_STA_SSID_MAX_LEN] = {0};
    char pass[WIFI_STA_PWD_MAX_LEN] = {0};
    if (nvs_wifi_read_credential(ssid, sizeof(ssid), pass, sizeof(pass)) == ESP_OK)
        snprintf(buf, len, "%s", ssid);
    memset(pass, 0, sizeof(pass));
}
