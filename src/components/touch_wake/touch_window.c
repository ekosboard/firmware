#include "touch_window.h"

uint32_t touch_window_offers(touch_window_cause_t cause)
{
    switch (cause)
    {
        case TOUCH_WINDOW_CAUSE_TOUCH:
            /* D2, D11: no HTTP, no Wi-Fi at the opening; the network only when a widget asks for it */
            return TOUCH_WINDOW_OFFER_WIFI_ON_DEMAND;
        default:
            return 0;
    }
}

void touch_window_open(touch_window_t *w, int64_t now_ms, uint32_t idle_ms, uint32_t max_ms)
{
    if (idle_ms < TOUCH_WINDOW_IDLE_MS_MIN)
        idle_ms = TOUCH_WINDOW_IDLE_MS_DEFAULT;
    if (max_ms < idle_ms)
        max_ms = idle_ms > TOUCH_WINDOW_MAX_MS_DEFAULT ? idle_ms : TOUCH_WINDOW_MAX_MS_DEFAULT;

    w->idle_ms = idle_ms;
    w->max_ms = max_ms;
    w->start_ms = now_ms;
    w->last_touch_ms = now_ms;
    w->touches = 0;
    w->ignored = 0;
}

bool touch_window_touch(touch_window_t *w, int64_t now_ms, bool refreshing)
{
    if (refreshing)
    {
        w->ignored++;
        return false;
    }
    /* The clock only goes forward here: a late sample must not shorten the delay */
    if (now_ms > w->last_touch_ms)
        w->last_touch_ms = now_ms;
    w->touches++;
    return true;
}

touch_window_state_t touch_window_state(const touch_window_t *w, int64_t now_ms)
{
    if (now_ms < w->start_ms)
        now_ms = w->start_ms;
    if (now_ms - w->start_ms >= (int64_t)w->max_ms)
        return TOUCH_WINDOW_END_MAX;
    if (now_ms - w->last_touch_ms >= (int64_t)w->idle_ms)
        return TOUCH_WINDOW_END_IDLE;
    return TOUCH_WINDOW_GOING;
}

uint32_t touch_window_remaining_ms(const touch_window_t *w, int64_t now_ms)
{
    if (touch_window_state(w, now_ms) != TOUCH_WINDOW_GOING)
        return 0;
    if (now_ms < w->start_ms)
        now_ms = w->start_ms;
    const int64_t until_max = (int64_t)w->max_ms - (now_ms - w->start_ms);
    const int64_t until_idle = (int64_t)w->idle_ms - (now_ms - w->last_touch_ms);
    const int64_t r = until_idle < until_max ? until_idle : until_max;
    return r > 0 ? (uint32_t)r : 0;
}

const char *touch_window_state_str(touch_window_state_t s)
{
    switch (s)
    {
        case TOUCH_WINDOW_GOING:    return "going";
        case TOUCH_WINDOW_END_IDLE: return "no touch for a while";
        case TOUCH_WINDOW_END_MAX:  return "time cap";
        default:                    return "?";
    }
}
