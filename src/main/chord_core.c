#include "chord_core.h"
#include <string.h>

/* Milliseconds from `from` to `now` in unsigned 32-bit arithmetic */
static inline uint32_t since(uint32_t now, uint32_t from)
{
    return now - from;
}

void chord_core_init(chord_core_t *c, uint32_t now_ms)
{
    memset(c, 0, sizeof(*c));
    c->phase = CHORD_PHASE_DISARMED;
    c->level = CHORD_LEVEL_NONE;
    /* The buttons are taken as pressed at the start: they must be seen released first */
    c->t_any_low = now_ms;
    c->t_both_low = now_ms;
}

static void resolve(chord_core_t *c)
{
    c->phase = CHORD_PHASE_COOLDOWN;
}

chord_event_t chord_core_step(chord_core_t *c, uint32_t now, bool sw1_low, bool sw2_low, bool allowed)
{
    const bool both = sw1_low && sw2_low;
    const bool any = sw1_low || sw2_low;
    chord_event_t ev = CHORD_EV_NONE;

    if (any)
        c->t_any_low = now;
    if (both)
        c->t_both_low = now;

    /* Both buttons up, and for long enough that it is not contact bounce */
    const bool all_up = !any && since(now, c->t_any_low) >= CHORD_RELEASE_GRACE_MS;

    switch (c->phase)
    {
        case CHORD_PHASE_DISARMED:
            if (!any && since(now, c->t_any_low) >= CHORD_ARM_RELEASE_MS)
                c->phase = CHORD_PHASE_IDLE;
            break;

        case CHORD_PHASE_IDLE:
            if (both)
            {
                c->phase = CHORD_PHASE_HOLD;
                c->t_hold_start = now;
                c->level = CHORD_LEVEL_NONE;
                c->shown_level = CHORD_LEVEL_NONE;
                c->refused = false;
            }
            break;

        case CHORD_PHASE_HOLD:
        {
            const bool held = both || since(now, c->t_both_low) < CHORD_RELEASE_GRACE_MS;
            if (!held)
            {
                /* released: nothing happened below 5 s, otherwise the confirmation goes on */
                c->phase = (c->level == CHORD_LEVEL_NONE) ? CHORD_PHASE_IDLE : CHORD_PHASE_WAIT_UP;
                break;
            }

            const uint32_t hold = since(now, c->t_hold_start);
            if (c->refused)
                break;      /* this hold was refused (an OTA runs): nothing more until the buttons are released */
            if (!allowed)
            {
                if (hold >= CHORD_NETWORK_MS)
                {
                    c->refused = true;
                    ev = CHORD_EV_REFUSED;
                }
                break;
            }

            if (c->level == CHORD_LEVEL_NONE && hold >= CHORD_NETWORK_MS)
            {
                c->level = CHORD_LEVEL_NETWORK;
                c->t_request = now;
                c->gesture_seen = true;
                ev = CHORD_EV_SHOW;
            }
            else if (c->level == CHORD_LEVEL_NETWORK && hold >= CHORD_FACTORY_MS)
            {
                c->level = CHORD_LEVEL_FACTORY;
                ev = CHORD_EV_SHOW;
            }
            break;
        }

        case CHORD_PHASE_WAIT_UP:
            if (both)
            {
                ev = CHORD_EV_CANCEL_BOTH;
                resolve(c);
            }
            else if (since(now, c->t_request) >= CHORD_SHOW_TIMEOUT_MS)
            {
                ev = CHORD_EV_CANCEL_NO_SCREEN;
                resolve(c);
            }
            else if (all_up && c->shown_level == c->level)
            {
                /* The confirmation window starts when the user can read the screen AND has let go */
                c->phase = CHORD_PHASE_CONFIRM;
                c->t_confirm_start = now;
                c->down[0] = c->down[1] = false;
            }
            break;

        case CHORD_PHASE_CONFIRM:
        {
            if (both)
            {
                ev = CHORD_EV_CANCEL_BOTH;
                resolve(c);
                break;
            }
            if (since(now, c->t_confirm_start) >= CHORD_CONFIRM_MS)
            {
                ev = CHORD_EV_CANCEL_TIMEOUT;
                resolve(c);
                break;
            }

            const bool low[2] = { sw1_low, sw2_low };
            for (int i = 0; i < 2; i++)
            {
                if (low[i] && !c->down[i])
                {
                    c->down[i] = true;
                    c->down_since[i] = now;
                }
                else if (!low[i] && c->down[i])
                {
                    c->down[i] = false;
                    if (since(now, c->down_since[i]) >= CHORD_SHORT_PRESS_MS)
                        ev = CHORD_EV_CANCEL_LONG;
                    else if (i == CHORD_CONFIRM_SWITCH - 1)
                        ev = CHORD_EV_CONFIRM;
                    else
                        ev = CHORD_EV_CANCEL_OTHER;
                    resolve(c);
                    break;
                }
            }
            break;
        }

        case CHORD_PHASE_COOLDOWN:
            if (all_up)
            {
                c->phase = CHORD_PHASE_IDLE;
                c->level = CHORD_LEVEL_NONE;
            }
            break;
    }

    if (chord_core_gesture_active(c))
        c->t_gesture_end = now;

    return ev;
}

void chord_core_screen_shown(chord_core_t *c, chord_level_t level)
{
    c->shown_level = level;
}

bool chord_core_gesture_active(const chord_core_t *c)
{
    switch (c->phase)
    {
        case CHORD_PHASE_HOLD:
            return c->level != CHORD_LEVEL_NONE;
        case CHORD_PHASE_WAIT_UP:
        case CHORD_PHASE_CONFIRM:
        case CHORD_PHASE_COOLDOWN:
            return true;
        default:
            return false;
    }
}

bool chord_core_owns_press(const chord_core_t *c, uint32_t press_start_ms)
{
    if (!c->gesture_seen)
        return false;
    if (chord_core_gesture_active(c))
        return true;
    /* signed difference: wrap-safe */
    return (int32_t)(press_start_ms - c->t_gesture_end) <= 0;
}
