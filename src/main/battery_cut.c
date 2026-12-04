#include "battery_policy.h"

#include "EPD.h"
#include "UI.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "ota_context.h"
#include "ota_validation.h"
#include "sdkconfig.h"

#include <stdbool.h>

/* The last step of the empty tier: cut the power by GPIO42, or, with no latch on the board, a long deep sleep.
 * The decisions are battery_logic.c (battery_cut_feed counts, battery_cut_gate says go or hold,
 * battery_logic_end_action picks cut or deep sleep: host-tested). This file does the hardware part in the order
 * that matters:
 *   1. the guards, read again now: USB, OTA session, e-paper refresh;
 *   2. the image is validated (CLAUDE.md: anything that cuts the power does it first);
 *   3. the NVS marker "cut for empty battery" is written and read back (a real cut takes the serial link and
 *      the RAM with it: the marker is the only trace, read at the next start by battery_monitor_init);
 *   4. GPIO42 high. When it works the board is gone a few ms later and nothing below runs. */

#ifdef CONFIG_PROVIDER_BATTERY

static const char *TAG = "BATTERY_CUT";

/* How long to wait for the power to go away after GPIO42 went high. The latch acts in microseconds: anything
 * longer means the cut did not take the board down. */
#define CUT_SETTLE_MS       3000
/* Let the log leave the UART (or USB-JTAG) before the link goes down */
#define CUT_LOG_FLUSH_MS    200

#ifdef CONFIG_BATTERY_CUT_ENABLE
#define CUT_WIRED   true
#else
#define CUT_WIRED   false
#endif

static bool s_cut_failed;       /* a cut was tried in this run and the board stayed powered: do not try again */

static bool ota_busy(void)
{
    bool in_progress = false;
    ota_context_get_status(NULL, NULL, &in_progress);
    return in_progress;
}

/* A refresh is running when the e-paper is up and its flush is not complete. In the wakes of the empty tier the
 * display is not ready (nothing draws), so this is false there; it guards the rest. */
static bool epd_busy(void)
{
    if (!ui_display_ready())
        return false;
    return (xEventGroupGetBits(get_epd_event_group()) & EPD_EVENT_FLUSH_COMPLETE) == 0;
}

static const char *gate_name(battery_cut_gate_t g)
{
    switch (g)
    {
        case BATTERY_CUT_GO:            return "go";
        case BATTERY_CUT_HOLD_NOT_DUE:  return "not due";
        case BATTERY_CUT_HOLD_USB:      return "USB plugged";
        case BATTERY_CUT_HOLD_OTA:      return "OTA session open";
        case BATTERY_CUT_HOLD_EPD:      return "e-paper refreshing";
        default:                        return "?";
    }
}

/* No latch (or a cut that did not take effect): the board sleeps deeply, a timer and PGOOD (USB plugged) wake it.
 * The next start reads the cell again (battery_policy_boot_hold) and goes back to the tier. Does not return. */
static void deep_sleep_until_usb(void)
{
    uint64_t minutes = CONFIG_BATTERY_CUT_DEEP_SLEEP_MIN;
    ESP_LOGW(TAG, "no power cut: deep sleep for %u min%s", (unsigned)minutes,
#ifdef CONFIG_BATTERY_PGOOD_ENABLE
             ", PGOOD (USB plugged) wakes it"
#else
             ""
#endif
    );

    ota_validation_validate_now("before deep sleep", OTA_VALIDATION_MIN_STABLE_BEFORE_SLEEP_MS);

    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    esp_sleep_enable_timer_wakeup(minutes * 60ULL * 1000000ULL);

#ifdef CONFIG_BATTERY_PGOOD_ENABLE
    /* PGOOD is open drain with no external pull-up: the RTC pull-up has to stay on during the sleep */
    const gpio_num_t pgood = (gpio_num_t)CONFIG_BATTERY_PGOOD_GPIO;
    if (esp_sleep_is_valid_wakeup_gpio(pgood))
    {
        rtc_gpio_init(pgood);
        rtc_gpio_set_direction(pgood, RTC_GPIO_MODE_INPUT_ONLY);
        rtc_gpio_pulldown_dis(pgood);
        rtc_gpio_pullup_en(pgood);
        esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
        esp_err_t err = esp_sleep_enable_ext1_wakeup_io(1ULL << pgood, ESP_EXT1_WAKEUP_ANY_LOW);
        if (err != ESP_OK)
            ESP_LOGE(TAG, "PGOOD wake-up not armed: %s (the timer still wakes the board)", esp_err_to_name(err));
    }
    else
    {
        ESP_LOGW(TAG, "GPIO%d cannot wake the board from deep sleep: timer only", (int)pgood);
    }
#endif

    vTaskDelay(pdMS_TO_TICKS(CUT_LOG_FLUSH_MS));
    esp_deep_sleep_start();
}

void battery_policy_cut(void)
{
    bool usb = battery_monitor_usb_now();
    battery_cut_gate_t gate = battery_cut_gate(true, usb, ota_busy(), epd_busy());
    if (gate != BATTERY_CUT_GO)
    {
        ESP_LOGW(TAG, "cut due but held: %s (tried again at the next wake-up)", gate_name(gate));
        return;
    }

    if (battery_logic_end_action(CUT_WIRED, s_cut_failed) == BATTERY_END_DEEP_SLEEP)
    {
        deep_sleep_until_usb();
        return;
    }

#ifdef CONFIG_BATTERY_CUT_ENABLE
    ota_validation_validate_now("before power cut", OTA_VALIDATION_MIN_STABLE_BEFORE_SLEEP_MS);

    /* The marker first: if it cannot be written, nothing is cut (a cut with no trace is worse than none) */
    if (!battery_monitor_cut_marker(true))
    {
        ESP_LOGE(TAG, "marker \"cut for empty battery\" not written or not read back: NO cut");
        return;
    }

    ESP_LOGW(TAG, "EMPTY CELL, no USB, no OTA, e-paper idle: cutting the power (GPIO%d high). Plug USB to start again.",
             CONFIG_BATTERY_CUT_GPIO);
    vTaskDelay(pdMS_TO_TICKS(CUT_LOG_FLUSH_MS));

    esp_err_t err = battery_monitor_cut_pull();
    vTaskDelay(pdMS_TO_TICKS(CUT_SETTLE_MS));

    /* Still running: the power did not go away */
    battery_monitor_cut_release();
    battery_monitor_cut_marker(false);
    if (battery_monitor_usb_now())
    {
        ESP_LOGW(TAG, "still powered and USB is plugged now: nothing is cut (GPIO42 released, marker cleared)");
        return;
    }

    ESP_LOGE(TAG, "GPIO42 driven (%s) and the board is still powered, no USB: no latch on this board? Marker cleared, "
             "no more cut in this run", esp_err_to_name(err));
    s_cut_failed = true;
    deep_sleep_until_usb();
#endif
}

#else /* battery provider not compiled: nothing is watched, nothing is cut */

void battery_policy_cut(void)
{
}

#endif
