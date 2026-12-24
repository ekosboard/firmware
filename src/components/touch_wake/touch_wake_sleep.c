#include "touch_wake_sleep.h"

#include <string.h>

/* No ESP-IDF include here: gcc on the host compiles this file too (tests/host/). */

/* ------------------------------------------------------------------------------------------------------ before a sleep */

void touch_wake_sleep_plan(const touch_wake_cfg_t *cfg, const touch_wake_env_t *env, time_t now, uint32_t timer_ms, bool locked,
                           touch_wake_sleep_plan_t *out)
{
    memset(out, 0, sizeof(*out));
    out->timer_ms = timer_ms;
    if (cfg == NULL || env == NULL)
        return;

    /* A controller that failed is tried again at every sleep: its failure does not keep it from being armed */
    touch_wake_env_t e = *env;
    e.touch_ok = true;

    touch_wake_decision_t d;
    touch_wake_decide(cfg, &e, now, &d);
    out->reason = d.reason;

    if (locked)
    {
        /* Nothing to arm until the next timer or button wake-up, and no bound to wake for */
        out->locked = d.active;
        return;
    }
    out->arm = d.active;

    /* A bound is worth a wake-up only while the board could listen: not without a time of day or on a low battery (both are looked at
     * again at the next wake-up, which happens anyway) */
    if (!d.active && d.reason != TOUCH_WAKE_REASON_OUTSIDE_RANGE)
        return;

    time_t when;
    if (!touch_wake_next_change(cfg, now, &when) || when <= now)
        return;

    const uint64_t cap_ms = (uint64_t)(when - now) * 1000u + TOUCH_WAKE_BOUND_MARGIN_MS;
    if (cap_ms + TOUCH_WAKE_BOUND_SLACK_MS < timer_ms)
    {
        out->timer_ms = (uint32_t)cap_ms;
        out->capped = true;
    }
}

void touch_wake_sleep_retry(touch_wake_sleep_plan_t *plan)
{
    plan->arm = false;
    if (plan->timer_ms > TOUCH_WAKE_ARM_RETRY_MS)
    {
        plan->timer_ms = TOUCH_WAKE_ARM_RETRY_MS;
        plan->capped = true;
    }
}

/* ------------------------------------------------------------------------------------------------------ after a sleep */

touch_wake_wake_t touch_wake_classify(bool armed, bool capped, bool cause_timer, bool cause_gpio, bool refused, bool button_low, bool int_low)
{
    if (button_low)
        return TOUCH_WAKE_WAKE_OTHER;
    if (armed && (cause_gpio || (refused && int_low)))
        return TOUCH_WAKE_WAKE_TOUCH;
    if (capped && cause_timer && !cause_gpio && !refused)
        return TOUCH_WAKE_WAKE_BOUND;
    return TOUCH_WAKE_WAKE_OTHER;
}

bool touch_wake_rest(uint32_t total_ms, int64_t elapsed_ms, uint32_t *rest_ms)
{
    if (elapsed_ms < 0)
        elapsed_ms = 0;
    if ((uint64_t)elapsed_ms >= total_ms)
        return false;
    const uint64_t rest = (uint64_t)total_ms - (uint64_t)elapsed_ms;
    if (rest < TOUCH_WAKE_MIN_REST_MS)
        return false;
    *rest_ms = (uint32_t)rest;
    return true;
}

/* ------------------------------------------------------------------------------------------------------ the pre-filter */

touch_wake_pre_t touch_wake_prefilter(const touch_wake_touch_t *t, const touch_wake_decision_t *d)
{
    if (t == NULL || d == NULL || !t->read_ok)
        return TOUCH_WAKE_PRE_I2C_ERROR;

    if (!d->active)
    {
        switch (d->reason)
        {
            case TOUCH_WAKE_REASON_OUTSIDE_RANGE:   return TOUCH_WAKE_PRE_OUTSIDE_RANGE;
            case TOUCH_WAKE_REASON_NO_TIME:         return TOUCH_WAKE_PRE_NO_TIME;
            case TOUCH_WAKE_REASON_BATTERY:         return TOUCH_WAKE_PRE_BATTERY;
            default:                                return TOUCH_WAKE_PRE_NOT_LISTENING;
        }
    }

    if ((t->status & TOUCH_WAKE_STATUS_READY) == 0)
        return TOUCH_WAKE_PRE_NO_DATA;
    const unsigned points = t->status & 0x0Fu;
    if (points == 0)
        return TOUCH_WAKE_PRE_NO_POINT;
    if (points > TOUCH_WAKE_MAX_POINTS)
        return TOUCH_WAKE_PRE_TOO_MANY;
    if ((t->status & TOUCH_WAKE_STATUS_LARGE) != 0 || t->size > TOUCH_WAKE_MAX_SIZE)
        return TOUCH_WAKE_PRE_LARGE;
    return TOUCH_WAKE_PRE_ACCEPT;
}

const char *touch_wake_pre_str(touch_wake_pre_t v)
{
    switch (v)
    {
        case TOUCH_WAKE_PRE_ACCEPT:         return "accepted";
        case TOUCH_WAKE_PRE_I2C_ERROR:      return "i2c error";
        case TOUCH_WAKE_PRE_NOT_LISTENING:  return "not listening";
        case TOUCH_WAKE_PRE_OUTSIDE_RANGE:  return "outside range";
        case TOUCH_WAKE_PRE_NO_TIME:        return "no time";
        case TOUCH_WAKE_PRE_BATTERY:        return "battery";
        case TOUCH_WAKE_PRE_NO_DATA:        return "no data";
        case TOUCH_WAKE_PRE_NO_POINT:       return "no point";
        case TOUCH_WAKE_PRE_TOO_MANY:       return "too many points";
        case TOUCH_WAKE_PRE_LARGE:          return "large contact";
        default:                            return "?";
    }
}

/* ------------------------------------------------------------------------------------------------------ the lock */

void touch_wake_lock_init(touch_wake_lock_t *l)
{
    memset(l, 0, sizeof(*l));
}

bool touch_wake_lock_is_locked(const touch_wake_lock_t *l)
{
    return l != NULL && l->locked;
}

bool touch_wake_lock_note_wake(touch_wake_lock_t *l, int64_t now_ms)
{
    if (l->locked)
        return false;
    if (l->n == TOUCH_WAKE_LOCK_WAKES)
    {
        memmove(&l->t_ms[0], &l->t_ms[1], (TOUCH_WAKE_LOCK_WAKES - 1) * sizeof(l->t_ms[0]));
        l->n--;
    }
    l->t_ms[l->n++] = now_ms;
    if (l->n == TOUCH_WAKE_LOCK_WAKES && now_ms - l->t_ms[0] <= TOUCH_WAKE_LOCK_WINDOW_MS)
    {
        l->locked = true;
        return true;
    }
    return false;
}

bool touch_wake_lock_note_arm_failure(touch_wake_lock_t *l, int64_t now_ms)
{
    if (l->locked)
        return false;
    if (l->nf == TOUCH_WAKE_LOCK_ARM_FAILS)
    {
        memmove(&l->f_ms[0], &l->f_ms[1], (TOUCH_WAKE_LOCK_ARM_FAILS - 1) * sizeof(l->f_ms[0]));
        l->nf--;
    }
    l->f_ms[l->nf++] = now_ms;
    if (l->nf == TOUCH_WAKE_LOCK_ARM_FAILS && now_ms - l->f_ms[0] <= TOUCH_WAKE_LOCK_ARM_WINDOW_MS)
    {
        l->locked = true;
        return true;
    }
    return false;
}

void touch_wake_lock_release(touch_wake_lock_t *l)
{
    l->locked = false;
    l->n = 0;
}
