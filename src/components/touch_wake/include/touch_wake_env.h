#ifndef TOUCH_WAKE_ENV_H
#define TOUCH_WAKE_ENV_H

/* What the board can do right now for the touch wake-up: the one place that asks the rest of the firmware (touch controller,
 * battery, clock). The decision itself is touch_wake_decide() (pure). Lot 2 reports a controller failure through
 * touch_wake_env_set_touch_ok(). */

#include "touch_wake.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Fills `env`: available = this image can wake by touch (CONFIG_EKOS_TOUCH_WAKE, which needs CONFIG_USE_GT911) and the controller was started
 * (gt911_init() succeeded in adding it to the bus), battery_ok = the battery tier is NORMAL (USB plugged counts), time_valid = the clock holds a time of day,
 * touch_ok = no failure was reported. */
void touch_wake_env_get(touch_wake_env_t *env);

/* The decision with the stored setting and the real clock: what the route answers. */
void touch_wake_status_now(const touch_wake_cfg_t *cfg, touch_wake_decision_t *out, touch_wake_env_t *env_out);

/* Lot 2: the wake-up path says that the controller does not answer (false) or answers again (true). */
void touch_wake_env_set_touch_ok(bool ok);

#ifdef __cplusplus
}
#endif

#endif /* TOUCH_WAKE_ENV_H */
