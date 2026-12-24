#include "wifi.h"
#include "wifi_rejoin_policy.h"
#include "wifi_switch.h"
#include "esp_timer.h"
#include "freertos/idf_additions.h"

/* The station tries its saved network again while the configuration window is open (ekos-firmware#72). What is decided
 * and when is in wifi_rejoin_policy.c (tested on the host); this file reads the context, owns the timer and makes the
 * attempt. Nothing runs outside the window: a board that sleeps has its radio off, and a timer wake is a cycle of its
 * own. The SSID and the password are never read or logged here: the driver already holds the network it was given. */

static const char *TAG = "wifi_rejoin";

static portMUX_TYPE         s_lock = portMUX_INITIALIZER_UNLOCKED;
static wifi_rejoin_t        s_rj;
static esp_timer_handle_t   s_timer = NULL;

static wifi_rejoin_link_t link_of(wifi_link_state_t state)
{
    switch (state)
    {
        case WIFI_LINK_CONNECTING:  return WIFI_REJOIN_LINK_CONNECTING;
        case WIFI_LINK_CONNECTED:   return WIFI_REJOIN_LINK_CONNECTED;
        case WIFI_LINK_FAILED:      return WIFI_REJOIN_LINK_FAILED;
        case WIFI_LINK_IDLE:
        default:                    return WIFI_REJOIN_LINK_IDLE;
    }
}

/* Read before the lock is taken: the callees take locks of their own. */
static wifi_rejoin_ctx_t read_ctx(void)
{
    wifi_link_info_t link;
    wifi_ap_record_t ap;

    wifi_link_get(&link);
    const wifi_rejoin_ctx_t c = {
        .sta_started = wifi_sta_is_started(),
        .setup_ap = wifi_ap_is_open() || wifi_event_sta_is_held(),
        .switching = check_wifi_is_switching(),
        .associated = esp_wifi_sta_get_ap_info(&ap) == ESP_OK,
        .link = link_of(link.state),
    };
    return c;
}

/* ms 0: stop the timer. Otherwise (re)start it. */
static void arm(uint32_t ms)
{
    if (s_timer == NULL)
        return;
    esp_timer_stop(s_timer);        /* an error when it was not running: nothing to do */
    if (ms != 0)
        esp_timer_start_once(s_timer, (uint64_t)ms * 1000ULL);
}

/* One attempt at the network the driver holds, scanned once. The event handler ends it by its own path: the retry
 * budget is used up on purpose (wifi_event_single_attempt()), so a failed scan is recorded as a failure at once and
 * the timer, already armed for the next round, goes on; GOT_IP ends it with wifi_rejoin_note_connected(). */
static void make_round(uint32_t round, uint32_t next_ms)
{
    ESP_LOGI(TAG, "no Wi-Fi while the configuration window is open: trying the saved network (round %lu, next in %lu s)",
            (unsigned long)round, (unsigned long)(next_ms / 1000));

    wifi_event_single_attempt();
    xEventGroupClearBits(s_wifi_event_group, WIFI_STA_CONNECTED_BIT | WIFI_STA_FAIL_BIT);
    wifi_link_attempt_begin();

    const esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK && err != ESP_ERR_WIFI_CONN)
    {
        /* No event will come, so the round ends here (the driver is not started, or holds no network). */
        ESP_LOGW(TAG, "esp_wifi_connect failed: %s", esp_err_to_name(err));
        wifi_link_attempt_failed();
        xEventGroupSetBits(s_wifi_event_group, WIFI_STA_FAIL_BIT);
    }
}

static void timer_cb(void *arg)
{
    (void)arg;
    const wifi_rejoin_ctx_t c = read_ctx();

    taskENTER_CRITICAL(&s_lock);
    const wifi_rejoin_step_t step = wifi_rejoin_timer(&s_rj, &c);
    const uint32_t round = s_rj.tries;
    taskEXIT_CRITICAL(&s_lock);

    if (step.action == WIFI_REJOIN_TRY)
        make_round(round, step.next_ms);

    /* Started again after the attempt: it never delays the next one, and a window that closed meanwhile stops it (a
     * stray fire of a timer started a moment too late is a STOP, wifi_rejoin_timer() does not trust it). */
    if (step.next_ms != 0 && s_timer != NULL)
        esp_timer_start_once(s_timer, (uint64_t)step.next_ms * 1000ULL);
}

void wifi_rejoin_setup(void)
{
    if (s_timer != NULL)
        return;

    wifi_rejoin_init(&s_rj);

    const esp_timer_create_args_t args = {
        .callback = timer_cb,
        .name = "wifi_rejoin",
    };
    if (esp_timer_create(&args, &s_timer) != ESP_OK)
    {
        s_timer = NULL;
        ESP_LOGE(TAG, "timer not created: a lost link will not be tried again during a configuration window");
    }
}

void wifi_rejoin_config_window(bool open)
{
    const wifi_rejoin_ctx_t c = read_ctx();

    taskENTER_CRITICAL(&s_lock);
    const uint32_t ms = wifi_rejoin_window(&s_rj, open, &c);
    taskEXIT_CRITICAL(&s_lock);

    arm(ms);
    if (ms != 0)
        ESP_LOGI(TAG, "configuration window open and no Wi-Fi: first try in %lu s", (unsigned long)(ms / 1000));
}

void wifi_rejoin_note_failed(void)
{
    const wifi_rejoin_ctx_t c = read_ctx();

    taskENTER_CRITICAL(&s_lock);
    const uint32_t ms = wifi_rejoin_failed(&s_rj, &c);
    taskEXIT_CRITICAL(&s_lock);

    if (ms != 0)
    {
        arm(ms);
        ESP_LOGI(TAG, "Wi-Fi lost while the configuration window is open: next try in %lu s", (unsigned long)(ms / 1000));
    }
}

void wifi_rejoin_note_connected(void)
{
    taskENTER_CRITICAL(&s_lock);
    const bool was_armed = s_rj.armed;
    const uint32_t rounds = s_rj.tries;
    wifi_rejoin_connected(&s_rj);
    taskEXIT_CRITICAL(&s_lock);

    if (was_armed)
    {
        arm(0);
        ESP_LOGI(TAG, "link back after %lu round(s)", (unsigned long)rounds);
    }
}

void wifi_rejoin_driver_stopped(void)
{
    taskENTER_CRITICAL(&s_lock);
    wifi_rejoin_stopped(&s_rj);
    taskEXIT_CRITICAL(&s_lock);
    arm(0);
}
