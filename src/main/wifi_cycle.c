#include "wifi_cycle.h"

/* No ESP-IDF include here: gcc on the host compiles this file too (tests/host/). */

wifi_cycle_plan_t wifi_cycle_plan(bool wifi_required, bool driver_up)
{
    if (!wifi_required)
        return WIFI_CYCLE_SKIP;
    return driver_up ? WIFI_CYCLE_WAIT : WIFI_CYCLE_START_AND_WAIT;
}

wifi_attempt_t wifi_cycle_attempt(bool driver_up, bool connected)
{
    if (!driver_up)
        return WIFI_ATTEMPT_NOT_MADE;
    return connected ? WIFI_ATTEMPT_CONNECTED : WIFI_ATTEMPT_FAILED;
}
