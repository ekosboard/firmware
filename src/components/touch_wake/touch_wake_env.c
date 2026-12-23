#include "touch_wake_env.h"

#include <time.h>

#include "sdkconfig.h"
#include "battery_monitor.h"
#include "clock_source.h"
#include "gt911.h"

static volatile bool s_touch_ok = true;

void touch_wake_env_set_touch_ok(bool ok)
{
    s_touch_ok = ok;
}

void touch_wake_env_get(touch_wake_env_t *env)
{
    env->available = false;
#if defined(CONFIG_USE_GT911) && defined(CONFIG_EKOS_TOUCH_WAKE)
    /* gt911_init() adds the device to the I2C bus: the handle is set only when the controller was started. Without CONFIG_EKOS_TOUCH_WAKE the
     * image cannot wake by touch, so it says so (the app shows nothing) even if the board has a controller. */
    env->available = gt911_get() != NULL && gt911_get()->dev != NULL;
#endif
    env->touch_ok = s_touch_ok;
    env->battery_ok = battery_monitor_tier() == BATTERY_TIER_NORMAL;

    clock_info_t clk;
    clock_source_get(&clk);
    env->time_valid = clk.source != CLOCK_SOURCE_NONE;
}

void touch_wake_status_now(const touch_wake_cfg_t *cfg, touch_wake_decision_t *out, touch_wake_env_t *env_out)
{
    touch_wake_env_t env;
    touch_wake_env_get(&env);
    if (env_out != NULL)
        *env_out = env;
    touch_wake_decide(cfg, &env, time(NULL), out);
}
