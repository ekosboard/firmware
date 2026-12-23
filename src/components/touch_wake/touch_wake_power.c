#include "touch_wake_power.h"

#include "sdkconfig.h"

#ifdef CONFIG_EKOS_TOUCH_WAKE

#include <string.h>
#include <time.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "gt911.h"
#include "touch_wake_env.h"
#include "touch_wake_store.h"

static const char *TAG = "TOUCH_WAKE";

/* Only the power manager task calls in here. */
static touch_wake_lock_t s_lock;
static touch_wake_cfg_t  s_cfg;         /* the setting read at the start of the sleep: it cannot change while the board sleeps */
static touch_wake_env_t  s_env;

static uint32_t s_touch_wakes, s_accepted, s_rejected, s_bound_wakes, s_arm_refused, s_locks, s_bus_errors;
static uint32_t s_reported;             /* the sum of the counters at the last summary line */
static bool     s_bus_error_logged;

static void log_summary(void)
{
    const uint32_t sum = s_touch_wakes + s_bound_wakes + s_arm_refused + s_locks + s_bus_errors;
    if (sum == s_reported)
        return;
    s_reported = sum;
    ESP_LOGI(TAG, "since the start: %lu touch wake-ups (%lu accepted, %lu rejected), %lu bound wake-ups, %lu arming refused, %lu locks, %lu bus errors",
             (unsigned long)s_touch_wakes, (unsigned long)s_accepted, (unsigned long)s_rejected, (unsigned long)s_bound_wakes,
             (unsigned long)s_arm_refused, (unsigned long)s_locks, (unsigned long)s_bus_errors);
}

void touch_wake_sleep_begin(uint32_t timer_ms, touch_wake_sleep_t *s)
{
    memset(s, 0, sizeof(*s));
    s->timer_ms = timer_ms;

    touch_wake_env_get(&s_env);
    if (!s_env.available)
        return;                         /* no controller, or none started: as before */

    touch_wake_store_load(&s_cfg);      /* an unreadable setting gives the default: off */

    touch_wake_sleep_plan_t plan;
    touch_wake_sleep_plan(&s_cfg, &s_env, time(NULL), timer_ms, touch_wake_lock_is_locked(&s_lock), &plan);

    gt911_t *g = gt911_get();
    const char *why = plan.locked ? "locked" : touch_wake_reason_str(plan.reason);   /* why it does not listen, for the line below */
    if (plan.arm)
    {
        switch (gt911_wake_arm(g))
        {
            case GT911_ARM_OK:
                s->armed = true;
                why = "";
                touch_wake_env_set_touch_ok(true);
                s_bus_error_logged = false;
                break;

            case GT911_ARM_INT_ACTIVE:
                s_arm_refused++;
                touch_wake_env_set_touch_ok(true);
                if (touch_wake_lock_note_arm_failure(&s_lock, esp_timer_get_time() / 1000))
                {
                    s_locks++;
                    why = "INT stays active, locked";
                    ESP_LOGW(TAG, "INT stays active after %d tries: not listening until the next timer or button wake-up", TOUCH_WAKE_LOCK_ARM_FAILS);
                    gt911_enter_sleep(g);
                }
                else
                {
                    why = "INT is active (a touch that goes on), new try soon";
                    touch_wake_sleep_retry(&plan);
                }
                break;

            case GT911_ARM_BUS_ERROR:
            default:
                s_bus_errors++;
                why = "touch_error";
                touch_wake_env_set_touch_ok(false);
                if (!s_bus_error_logged)
                {
                    s_bus_error_logged = true;
                    ESP_LOGE(TAG, "the touch controller does not answer: not listening (tried again at every sleep)");
                }
                break;
        }
    }
    else
    {
        /* Not listening: the controller sleeps (5 mA less). A no-op when it already does. */
        gt911_enter_sleep(g);
    }

    s->capped = plan.capped;
    s->timer_ms = plan.timer_ms;

    /* One line per sleep while the setting is on, for the soaks: what the board does and why */
    if (s_cfg.enabled)
        ESP_LOGI(TAG, "sleep %lu ms (asked %lu): %s%s%s%s%s", (unsigned long)s->timer_ms, (unsigned long)timer_ms,
                 s->armed ? "listening" : "not listening", why[0] != '\0' ? " (" : "", why, why[0] != '\0' ? ")" : "",
                 s->capped ? ", timer cut" : "");
}

touch_wake_wake_t touch_wake_sleep_end(const touch_wake_sleep_t *s, bool refused, bool cause_timer, bool cause_gpio, bool button_low,
                                       bool source_active, touch_wake_pre_t *verdict)
{
    gt911_t *g = gt911_get();
    if (verdict != NULL)
        *verdict = TOUCH_WAKE_PRE_ACCEPT;

    /* Read at once: a pulse of INT lasts 15 ms and the sleep is over a millisecond or two after it. A sleep that was refused because INT was
     * already low is a touch whatever the pin reads now (a finger that stays pulses it every 15 ms: seen on the board, a third of the series
     * ended with a full cycle taken as a timer wake-up, 13 to 37 s early, when only the level was looked at) */
    const bool int_low = s->armed && (source_active || gt911_int_level(g) == 0);
    const touch_wake_wake_t kind = touch_wake_classify(s->armed, s->capped, cause_timer, cause_gpio, refused, button_low, int_low);

    if (s->armed)
        gt911_wake_disarm(g);

    if (kind == TOUCH_WAKE_WAKE_TOUCH)
    {
        gt911_peek_t p;
        const esp_err_t err = gt911_peek(g, &p);
        const touch_wake_touch_t t = { .read_ok = err == ESP_OK && p.read_ok, .status = p.status, .size = p.size };

        /* The battery and the clock as they are now. The controller has just answered, or the verdict says it did not: the decision takes it as working */
        touch_wake_env_t env;
        touch_wake_env_get(&env);
        env.touch_ok = true;
        touch_wake_decision_t d;
        touch_wake_decide(&s_cfg, &env, time(NULL), &d);

        const touch_wake_pre_t v = touch_wake_prefilter(&t, &d);
        if (verdict != NULL)
            *verdict = v;
        touch_wake_env_set_touch_ok(t.read_ok);

        s_touch_wakes++;
        if (v == TOUCH_WAKE_PRE_ACCEPT)
            s_accepted++;
        else
            s_rejected++;
        ESP_LOGI(TAG, "touch wake-up #%lu: %s (status 0x%02x, %u point(s), size %u, INT %s)", (unsigned long)s_touch_wakes,
                 touch_wake_pre_str(v), t.status, (unsigned)(t.status & 0x0Fu), (unsigned)t.size, int_low ? "low" : "back at rest");

        if (touch_wake_lock_note_wake(&s_lock, esp_timer_get_time() / 1000))
        {
            s_locks++;
            ESP_LOGW(TAG, "%d touch wake-ups in %d s: not listening until the next timer or button wake-up", TOUCH_WAKE_LOCK_WAKES,
                     TOUCH_WAKE_LOCK_WINDOW_MS / 1000);
            gt911_enter_sleep(g);
        }
    }
    else if (kind == TOUCH_WAKE_WAKE_BOUND)
    {
        s_bound_wakes++;
        ESP_LOGI(TAG, "bound or retry wake-up (the ranges or the arming are looked at again, the timer goes on)");
    }
    else
    {
        /* A timer or a button: the board is awake for a cycle or a session, and listens again at the next sleep */
        touch_wake_real_wake();
    }
    return kind;
}

void touch_wake_real_wake(void)
{
    touch_wake_lock_release(&s_lock);
    log_summary();
}

#endif /* CONFIG_EKOS_TOUCH_WAKE */
