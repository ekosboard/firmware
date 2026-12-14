#include "sleep_wake.h"

/* No ESP-IDF include here: gcc on the host compiles this file too (tests/host/). */

sleep_wake_t sleep_wake_resolve(bool slept_ok, uint32_t causes, bool button_low,
                                uint32_t bit_timer, uint32_t bit_gpio, uint32_t bit_undefined)
{
    sleep_wake_t r = { .causes = causes, .refused = false };

    /* "Undefined" is what the IDF reports when no sleep took place; a real wake-up always names a cause */
    uint32_t known = causes & ~bit_undefined;
    if (slept_ok && known != 0)
    {
        r.causes = known;
        return r;
    }

    r.refused = true;
    r.causes = button_low ? bit_gpio : bit_timer;
    return r;
}
