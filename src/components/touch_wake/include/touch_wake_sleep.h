#ifndef TOUCH_WAKE_SLEEP_H
#define TOUCH_WAKE_SLEEP_H

/* The rules of a light sleep that a touch can cut short (touch wake-up, lot 2). Pure C, no ESP-IDF call: gcc on the host tests it
 * (tests/host/run.sh). The hardware side is touch_wake_power.h (it calls these in the order of the power manager's loop).
 *
 * One sleep, as the power manager sees it: it is asked for `timer_ms` of sleep. Before the sleep it asks `touch_wake_sleep_plan()`
 * whether the touch controller listens (GPIO48 armed as a wake source) and for what timer to program: the one asked for, or an earlier
 * one that ends just after the next bound of the ranges, so that the controller is armed (or put to sleep) when a range starts (or ends).
 * After the sleep, `touch_wake_classify()` says what woke the board. A touch or a bound is NOT a wake-up of the cycle: the board checks
 * (`touch_wake_prefilter()`), then goes back to sleep for what is left of the timer (`touch_wake_rest()`), with no display, no Wi-Fi and
 * no battery reading. A timer or a button wake is the normal path, and releases the lock. */

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include "touch_wake.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------------------------------------------ before a sleep */

/* A bound wake lands this long AFTER the bound: the clock has whole seconds, so `time()` can still read the second before. */
#define TOUCH_WAKE_BOUND_MARGIN_MS  1000u
/* A bound that is less than this long before the end of the timer asked for is left to that wake-up (it decides again anyway): the
 * ranges have the precision of the cycle, which is 60 s at the shortest. Only a bound further away than this cuts the timer. */
#define TOUCH_WAKE_BOUND_SLACK_MS   60000u

typedef struct {
    bool                arm;        /* the controller listens in this sleep: GPIO48 is armed as a wake source */
    bool                capped;     /* timer_ms ends at a bound of the ranges, before the timer asked for */
    bool                locked;     /* the lock holds the listening back until the next timer or button wake-up */
    uint32_t            timer_ms;   /* the timer to program */
    touch_wake_reason_t reason;     /* why it does not listen (option on, controller there): the API's inactive_reason; NONE otherwise */
} touch_wake_sleep_plan_t;

/* `env.touch_ok` is NOT looked at: a controller that failed is tried again at every sleep (the caller reports the outcome). `locked` is
 * the state of the lock (below). The bound is looked for only while the board could listen at all (the option on, a controller, a time of
 * day, a battery tier that allows it): it is the next change of the ranges, `touch_wake_next_change()`. */
void touch_wake_sleep_plan(const touch_wake_cfg_t *cfg, const touch_wake_env_t *env, time_t now, uint32_t timer_ms, bool locked,
                           touch_wake_sleep_plan_t *out);

/* The controller was asked to listen and INT stayed active (a finger down for more than 300 ms): the board must not stay deaf until the end of
 * a timer that may last hours, so its sleep is cut to TOUCH_WAKE_ARM_RETRY_MS and it looks again (after TOUCH_WAKE_LOCK_ARM_FAILS refusals in a
 * row the lock takes over). Cuts `plan` the way a bound does (capped), when its timer is longer than that. */
#define TOUCH_WAKE_ARM_RETRY_MS     3000u
void touch_wake_sleep_retry(touch_wake_sleep_plan_t *plan);

/* ------------------------------------------------------------------------------------------------------ after a sleep */

typedef enum {
    TOUCH_WAKE_WAKE_OTHER = 0,      /* the end of the timer, a button, anything that is not ours: the normal wake-up path */
    TOUCH_WAKE_WAKE_TOUCH,          /* GPIO48 woke the board */
    TOUCH_WAKE_WAKE_BOUND,          /* the timer ended at a bound of the ranges, before the timer asked for */
} touch_wake_wake_t;

/* armed / capped: from the plan of the sleep. cause_timer, cause_gpio: the causes the power manager resolved (sleep_wake_resolve()).
 * refused: the sleep did not happen (a wake source was already due). button_low: one of the two buttons is low now. int_low: INT of the
 * controller is low now (its active level).
 * A button wins over everything (it opens the configuration session). Otherwise, with GPIO48 armed, a GPIO wake-up is a touch, and so is
 * a refused sleep with INT low (the touch came between the arming and the sleep). A timer that ended a capped sleep is a bound. Not armed:
 * a GPIO wake-up with no button low is the button that was released already, as before. */
touch_wake_wake_t touch_wake_classify(bool armed, bool capped, bool cause_timer, bool cause_gpio, bool refused, bool button_low, bool int_low);

#define TOUCH_WAKE_MIN_REST_MS      50u     /* below this, the timer counts as ended (a light sleep needs a margin) */

/* The sleep went on for `elapsed_ms` of the `total_ms` asked for. True with the time left in *rest_ms: sleep again for that long. False: the
 * timer has ended (or is about to), take it as the timer wake-up. A negative elapsed time counts as none. */
bool touch_wake_rest(uint32_t total_ms, int64_t elapsed_ms, uint32_t *rest_ms);

/* ------------------------------------------------------------------------------------------------------ the pre-filter */

/* What the controller said at the wake-up (register 0x814E and the first point), read by touch_wake_power.c. */
typedef struct {
    bool     read_ok;       /* the read worked */
    uint8_t  status;        /* 0x814E as read: bit 7 = data ready, bit 6 = large-area touch, bits 3..0 = number of points */
    uint16_t size;          /* size of the first point (0 when there is none) */
} touch_wake_touch_t;

#define TOUCH_WAKE_STATUS_READY     0x80u
#define TOUCH_WAKE_STATUS_LARGE     0x40u   /* "large detect" of the controller: a palm. Never set by a finger in the 89 touches of lot 0 */
#define TOUCH_WAKE_MAX_POINTS       2u      /* a third point is a hand, not a tap */
#define TOUCH_WAKE_MAX_SIZE         80u     /* fingers read 15..78 (lot 0, 89 touches) and 16..49 (2026-12-23); a flat palm 73..188, with the large-area flag (0x40) on the bigger ones */

typedef enum {
    TOUCH_WAKE_PRE_ACCEPT = 0,      /* a real touch, in a range, on a battery that allows it */
    TOUCH_WAKE_PRE_I2C_ERROR,       /* the controller did not answer */
    TOUCH_WAKE_PRE_NOT_LISTENING,   /* the setting is off or the controller is not there any more (cannot happen with GPIO48 armed) */
    TOUCH_WAKE_PRE_OUTSIDE_RANGE,   /* the range closed between the arming and the touch */
    TOUCH_WAKE_PRE_NO_TIME,
    TOUCH_WAKE_PRE_BATTERY,
    TOUCH_WAKE_PRE_NO_DATA,         /* INT pulsed with no data ready: noise, or the end of a touch already read */
    TOUCH_WAKE_PRE_NO_POINT,        /* data ready with no point: the finger just left */
    TOUCH_WAKE_PRE_TOO_MANY,        /* three points or more */
    TOUCH_WAKE_PRE_LARGE,           /* the large-area flag, or a point bigger than TOUCH_WAKE_MAX_SIZE */
} touch_wake_pre_t;

/* `d` is touch_wake_decide() computed at the wake-up with the controller taken as working (it just answered). The checks that cost nothing
 * come first: a read that failed, then the decision, then what the controller saw. */
touch_wake_pre_t touch_wake_prefilter(const touch_wake_touch_t *t, const touch_wake_decision_t *d);
const char *touch_wake_pre_str(touch_wake_pre_t v);     /* "accepted", "i2c error", "outside range", ... */

/* ------------------------------------------------------------------------------------------------------ the lock */

/* A touch that does not stop must not keep the board awake or wake it again and again. Two things hold the listening back until the next
 * timer or button wake-up (and put the controller to sleep):
 *  - TOUCH_WAKE_LOCK_ARM_FAILS refusals to arm within TOUCH_WAKE_LOCK_ARM_WINDOW_MS (INT stays active: a finger or an object resting on the
 *    screen; each refusal is followed by a new try after TOUCH_WAKE_ARM_RETRY_MS). Not "in a row": with a finger that stays, the arming
 *    succeeds now and then (INT is high between two frames), and a count that a success sets back to zero never reached the limit in 45 s
 *    of a held finger on the desk board. A timer wake-up does not forget them: an object that stays is given up at the first try of the
 *    next cycles, not after three tries each time;
 *  - TOUCH_WAKE_LOCK_WAKES touch wake-ups within TOUCH_WAKE_LOCK_WINDOW_MS (a noisy line: a charger, water). A tap gives one to three
 *    wake-ups (lot 0: 27 wake-ups for 24 taps, then 47 for 30), so a person tapping cannot reach it. */
#define TOUCH_WAKE_LOCK_WAKES           16
#define TOUCH_WAKE_LOCK_WINDOW_MS       10000
#define TOUCH_WAKE_LOCK_ARM_FAILS       3
#define TOUCH_WAKE_LOCK_ARM_WINDOW_MS   60000

typedef struct {
    uint8_t  n;                                     /* touch wake-ups held in t_ms (the last ones) */
    int64_t  t_ms[TOUCH_WAKE_LOCK_WAKES];
    uint8_t  nf;                                    /* refusals to arm held in f_ms (the last ones) */
    int64_t  f_ms[TOUCH_WAKE_LOCK_ARM_FAILS];
    bool     locked;
} touch_wake_lock_t;

void touch_wake_lock_init(touch_wake_lock_t *l);
bool touch_wake_lock_is_locked(const touch_wake_lock_t *l);
/* A touch wake-up (accepted or not) at `now_ms` (any clock that counts the sleep). True when this one locks. */
bool touch_wake_lock_note_wake(touch_wake_lock_t *l, int64_t now_ms);
/* The controller refused to be armed at `now_ms` (INT still active). True when this one locks. */
bool touch_wake_lock_note_arm_failure(touch_wake_lock_t *l, int64_t now_ms);
/* A timer or button wake-up: the board is awake for the cycle, the lock and the touch wake-ups are forgotten; the refusals to arm are not
 * (they expire by themselves after TOUCH_WAKE_LOCK_ARM_WINDOW_MS). */
void touch_wake_lock_release(touch_wake_lock_t *l);

#ifdef __cplusplus
}
#endif

#endif /* TOUCH_WAKE_SLEEP_H */
