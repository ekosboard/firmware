#include "wifi_rejoin_policy.h"

/* No ESP-IDF include here: gcc on the host compiles this file too (components/wifi/tests/host/). */

uint32_t wifi_rejoin_delay_ms(uint32_t tries)
{
    uint32_t delay = WIFI_REJOIN_FIRST_MS;

    for (uint32_t i = 0; i < tries && delay < WIFI_REJOIN_MAX_MS; i++)
        delay *= 2;
    return delay > WIFI_REJOIN_MAX_MS ? WIFI_REJOIN_MAX_MS : delay;
}

void wifi_rejoin_init(wifi_rejoin_t *r)
{
    r->window_open = false;
    r->armed = false;
    r->tries = 0;
}

/* The timer may be armed: the radio runs and the station is not kept idle by the setup access point. */
static bool may_arm(const wifi_rejoin_ctx_t *c)
{
    return c->sta_started && !c->setup_ap;
}

uint32_t wifi_rejoin_window(wifi_rejoin_t *r, bool open, const wifi_rejoin_ctx_t *c)
{
    r->tries = 0;
    r->armed = false;
    r->window_open = open;

    if (open && may_arm(c) && c->link == WIFI_REJOIN_LINK_FAILED)
    {
        r->armed = true;
        return wifi_rejoin_delay_ms(0);
    }
    return 0;
}

uint32_t wifi_rejoin_failed(wifi_rejoin_t *r, const wifi_rejoin_ctx_t *c)
{
    if (!r->window_open || r->armed || !may_arm(c))
        return 0;
    r->armed = true;
    return wifi_rejoin_delay_ms(r->tries);
}

void wifi_rejoin_connected(wifi_rejoin_t *r)
{
    r->tries = 0;
    r->armed = false;
}

void wifi_rejoin_stopped(wifi_rejoin_t *r)
{
    r->window_open = false;
    r->armed = false;
    r->tries = 0;
}

wifi_rejoin_step_t wifi_rejoin_timer(wifi_rejoin_t *r, const wifi_rejoin_ctx_t *c)
{
    const wifi_rejoin_step_t stop = { WIFI_REJOIN_STOP, 0 };

    if (!r->armed)
        return stop;        /* a timer that fired after the window closed, or after the link came back */

    if (c->link == WIFI_REJOIN_LINK_CONNECTED)
    {
        wifi_rejoin_connected(r);
        return stop;
    }
    if (!r->window_open || !may_arm(c))
    {
        r->armed = false;
        return stop;
    }

    if (c->switching || c->associated || c->link != WIFI_REJOIN_LINK_FAILED)
    {
        /* An attempt is running, the app is switching networks, or the link is up and waits for an address: not now. */
        const wifi_rejoin_step_t wait = { WIFI_REJOIN_WAIT, wifi_rejoin_delay_ms(r->tries) };
        return wait;
    }

    if (r->tries < UINT32_MAX)
        r->tries++;
    const wifi_rejoin_step_t try_now = { WIFI_REJOIN_TRY, wifi_rejoin_delay_ms(r->tries) };
    return try_now;
}
