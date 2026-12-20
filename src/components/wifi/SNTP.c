#include "clock_source.h"
#include "esp_timer.h"
#include "filesystem_interface.h"
#include "timezone_config.h"
#include "wifi.h"

static const char *TAG = "wifi SNTP";

/* How long a session that has an address waits before saying that SNTP did not answer (the client goes on trying until the
 * Wi-Fi stops, see stop_sntp()). */
#define SNTP_ANSWER_WAIT_MS     10000

/* Posted by the sync callback (tcpip task) to the default event loop: what follows a success is done there, in the system
 * event task, as it always was, and not in the tcpip task (3 KB of stack, the NVS and the local time do not belong there). */
ESP_EVENT_DEFINE_BASE(EKOS_SNTP_EVENT);
#define EKOS_SNTP_SYNCED    0

static volatile bool s_synced;          /* the current client got an answer */
static esp_timer_handle_t s_watch;      /* the "no answer after 10 s" log */
static bool s_handler_registered;

/* After a success: the timezone of the user is in force (no change when it already was), the local time that is logged and
 * the timestamp that is stored are the one of the zone in the NVS. Runs in the system event task. */
static void sntp_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg; (void)base; (void)id; (void)data;
    time_t now = time(NULL);
    struct tm timeinfo;
    char strftime_buf[64];

    timezone_config_apply();
    localtime_r(&now, &timeinfo);
    strftime(strftime_buf, sizeof(strftime_buf), "%c", &timeinfo);
    nvs_setup_state_write_timestamp((int64_t)now);

    ESP_LOGI(TAG, "The current local date/time is: %s", strftime_buf);
}

/* The sync callback of esp_netif_sntp, called in the tcpip task after settimeofday(), at every success, a late one included:
 * the board records that SNTP set the clock (clock_source, fw#68) and asks for the rest to be done. */
static void sntp_synced(struct timeval *tv)
{
    s_synced = true;
    clock_source_note_sntp(tv);
    esp_event_post(EKOS_SNTP_EVENT, EKOS_SNTP_SYNCED, NULL, 0, 0);
}

static void sntp_watch_cb(void *arg)
{
    (void)arg;
    if (!s_synced)
        ESP_LOGE(TAG, "Failed to update system time within %d s timeout (the client keeps trying until the Wi-Fi stops)",
                SNTP_ANSWER_WAIT_MS / 1000);
}

/* Starts SNTP for the session that has just got an address, and returns at once: the event task is not held for the answer
 * (up to 10 s per session when no server answers). The answer comes through sntp_synced(), whenever it comes during the
 * session; stop_sntp() ends the client with the Wi-Fi. A client left by an earlier session is stopped first, so that this
 * one starts clean (esp_netif_sntp_init() refuses a second client: before fw#68 a failed session left its client alive and
 * the next sessions logged "already initialized"). */
/* @Return: */
/*     - ESP_OK when the client runs */
/*     - the error of esp_netif_sntp_init() otherwise (logged). */
esp_err_t init_sntp(void)
{
    if (!s_handler_registered)
    {
        esp_err_t err = esp_event_handler_register(EKOS_SNTP_EVENT, EKOS_SNTP_SYNCED, sntp_event_handler, NULL);
        if (err != ESP_OK)
            ESP_LOGE(TAG, "event handler not registered: %s", esp_err_to_name(err));
        s_handler_registered = (err == ESP_OK);
    }
    if (s_watch == NULL)
    {
        const esp_timer_create_args_t args = { .callback = sntp_watch_cb, .name = "sntp_watch" };
        if (esp_timer_create(&args, &s_watch) != ESP_OK)
            s_watch = NULL;
    }

    stop_sntp();
    s_synced = false;

    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    config.wait_for_sync = false;       /* nobody waits: the callback tells */
    config.sync_cb = sntp_synced;
    esp_err_t err = esp_netif_sntp_init(&config);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "SNTP not started: %s", esp_err_to_name(err));
        return err;
    }
    if (s_watch != NULL)
        esp_timer_start_once(s_watch, (uint64_t)SNTP_ANSWER_WAIT_MS * 1000);
    return ESP_OK;
}

/* Ends the client of this session (nothing when there is none). clean_stop_wifi() calls it before the Wi-Fi goes: lwIP
 * counts its retries in ticks that stop in light sleep, a client left alive would come back at the next session half way
 * through its schedule. */
void stop_sntp(void)
{
    if (s_watch != NULL)
        esp_timer_stop(s_watch);
    esp_netif_sntp_deinit();
}
