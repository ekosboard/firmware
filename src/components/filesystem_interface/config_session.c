#include "config_session.h"

#include <string.h>

bool config_session_display_parse(const char *s, config_session_display_t *out)
{
    if (s == NULL)
        return false;
    if (strcmp(s, CONFIG_SESSION_STR_SCREEN) == 0)
    {
        if (out != NULL)
            *out = CONFIG_SESSION_SCREEN;
        return true;
    }
    if (strcmp(s, CONFIG_SESSION_STR_SILENT) == 0)
    {
        if (out != NULL)
            *out = CONFIG_SESSION_SILENT;
        return true;
    }
    return false;
}

const char *config_session_display_str(config_session_display_t d)
{
    return d == CONFIG_SESSION_SILENT ? CONFIG_SESSION_STR_SILENT : CONFIG_SESSION_STR_SCREEN;
}

config_session_display_t config_session_display_from_stored(const char *s)
{
    config_session_display_t d = CONFIG_SESSION_SCREEN;
    if (!config_session_display_parse(s, &d))
        return CONFIG_SESSION_SCREEN;
    return d;
}

config_session_plan_t config_session_decide(const config_session_ctx_t *ctx)
{
    config_session_plan_t p = {
        .draw_screen = ctx->screen_built_in,
        .silent = false,
        .timeout_ms = ctx->base_ms,
        .reason = "setting: screen",
    };

    if (ctx->post_update)
    {
        p.reason = "window after an OTA update";
        return p;
    }
    if (!ctx->wifi_connected)
    {
        p.reason = "no Wi-Fi";
        return p;
    }

    if (!ctx->screen_built_in)
        p.reason = "Config mode screen not built in";
    else if (ctx->setting == CONFIG_SESSION_SILENT)
        p.reason = "setting: silent";
    else
        return p;

    p.draw_screen = false;
    p.silent = true;
    if (ctx->battery_low && ctx->low_battery_ms < ctx->base_ms)
    {
        p.timeout_ms = ctx->low_battery_ms;
        p.reason = ctx->screen_built_in ? "setting: silent, battery low" : "Config mode screen not built in, battery low";
    }
    return p;
}

config_session_corner_plan_t config_session_corner_decide(const config_session_corner_ctx_t *ctx)
{
    config_session_corner_plan_t p = { .show = false, .reason = "session shows the Config mode screen" };

    if (!ctx->silent)
        return p;
    if (ctx->system_screen)
    {
        p.reason = "a system screen is on the display";
        return p;
    }
    if (ctx->side_bar_on_screen)
    {
        p.reason = "the side bar is on the active screen and shows the gear";
        return p;
    }
    p.show = true;
    p.reason = "silent session, no side bar on the active screen";
    return p;
}
