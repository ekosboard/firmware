#ifndef SLEEP_WAKE_H
#define SLEEP_WAKE_H

/* What the power manager takes from a light sleep that may have been refused (fw#78). No ESP-IDF call: gcc on
 * the host tests it (main/tests/host/).
 *
 * esp_light_sleep_start() returns an error WITHOUT sleeping when a wake source is already due: a timer of 0 ms
 * (the update manager asks for it when a widget is due now: "Send notif: 0"), a timer shorter than the minimum
 * sleep, a button already low. esp_sleep_get_wakeup_causes() then still says "undefined" (it only has a meaning
 * after a sleep that really happened), and the loop that waited for it to change never ended: task_wdt every 10 s,
 * buttons dead until a reset (journal 2026-12-04, 10:05:09 and 11:05:12). A refused sleep is a wake-up that
 * happened at once: the cause is the one that made it impossible. */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t causes;        /* wake-up causes (bit mask, same bits as esp_sleep_get_wakeup_causes()) */
    bool     refused;       /* the sleep did not happen: the caller must not spin on it */
} sleep_wake_t;

/* slept_ok: esp_light_sleep_start() returned ESP_OK. causes: esp_sleep_get_wakeup_causes(). button_low: one of the
 * two wake buttons is low now. bit_timer, bit_gpio, bit_undefined: the BIT() of the three causes.
 * A sleep that happened keeps its causes; one that did not (or that reports nothing known) becomes a GPIO
 * wake-up when a button is low (a held button must still be a press), a timer wake-up otherwise. */
sleep_wake_t sleep_wake_resolve(bool slept_ok, uint32_t causes, bool button_low,
                                uint32_t bit_timer, uint32_t bit_gpio, uint32_t bit_undefined);

/* Pause before trying to sleep again after a refusal, so that a refusal that repeats (a button held on the
 * empty cell, where the power manager lies down again at once) does not become a busy loop. */
#define SLEEP_WAKE_RETRY_PAUSE_MS   1000

#ifdef __cplusplus
}
#endif

#endif /* SLEEP_WAKE_H */
