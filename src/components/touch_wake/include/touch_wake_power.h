#ifndef TOUCH_WAKE_POWER_H
#define TOUCH_WAKE_POWER_H

/* The touch wake-up in the loop of the power manager (power_manager_task.c), CONFIG_EKOS_TOUCH_WAKE. The rules are touch_wake_sleep.h (pure,
 * tested on the host); this file is the hardware around them: the controller (gt911.h), the stored setting, the clock, the battery.
 *
 * Before each light sleep: touch_wake_sleep_begin(): either the controller listens (awake, INT armed as a wake source) or it sleeps, and the
 * timer to program may be cut at the next bound of the ranges. After it: touch_wake_sleep_end(): what woke the board; a touch or a bound
 * is looked at there (pre-filter, lock) and the caller goes back to sleep for the rest of the timer, with no display and no Wi-Fi. */

#include <stdbool.h>
#include <stdint.h>

#include "touch_wake_sleep.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool     armed;         /* INT (GPIO48) is a wake source for this sleep */
    bool     capped;        /* timer_ms ends at a bound of the ranges (or at a new try to arm), before the timer asked for */
    uint32_t timer_ms;      /* the timer to program */
} touch_wake_sleep_t;

/* `timer_ms` is the time left to sleep. Without a started touch controller, or with the setting off, nothing is touched and the timer is
 * the one asked for. Takes up to 300 ms when INT is active (a finger down). */
void touch_wake_sleep_begin(uint32_t timer_ms, touch_wake_sleep_t *s);

/* Right after esp_light_sleep_start(): `refused` = the sleep did not happen, cause_timer / cause_gpio = the causes the power manager
 * resolved, button_low = one of the two buttons is low now (read it first), source_active = the sleep was refused because a wake source was already active
 * (ESP_ERR_SLEEP_REJECT: with INT armed, a touch that goes on). Takes the wake source away. When the wake-up is a touch, reads
 * the controller and runs the pre-filter (`*verdict` when not NULL: TOUCH_WAKE_PRE_ACCEPT is a touch to act on; in lot 2 nothing acts on it).
 * Returns what woke the board: OTHER is the normal path (the lock is released), TOUCH and BOUND mean "sleep again for the rest". */
touch_wake_wake_t touch_wake_sleep_end(const touch_wake_sleep_t *s, bool refused, bool cause_timer, bool cause_gpio, bool button_low,
                                       bool source_active, touch_wake_pre_t *verdict);

/* The board takes a wake-up as the end of its timer or as a button although touch_wake_sleep_end() said TOUCH or BOUND (the timer was about to
 * ring): the lock is released, as for any other timer wake-up. */
void touch_wake_real_wake(void);

#ifdef __cplusplus
}
#endif

#endif /* TOUCH_WAKE_POWER_H */
