#include "epd_refresh_counter.h"

#define MARK      0x80000000u
#define COUNT_MAX 0x7FFFFFFEu /* saturates: nothing consumes the count during a long session */

void epd_refresh_counter_init(epd_refresh_counter_t *c)
{
    atomic_init(&c->state, 0);
}

bool epd_refresh_counter_partial(epd_refresh_counter_t *c, uint32_t *count)
{
    uint32_t old = atomic_load(&c->state);
    uint32_t next;
    bool counted;

    do {
        if (old & MARK) {          /* the redraw after a clear: not an extra partial refresh */
            next = 0;
            counted = false;
        } else {
            next = (old < COUNT_MAX) ? old + 1 : old;
            counted = true;
        }
    } while (!atomic_compare_exchange_weak(&c->state, &old, next));

    if (count != NULL) {
        *count = next & ~MARK;
    }
    return counted;
}

void epd_refresh_counter_cleared(epd_refresh_counter_t *c)
{
    atomic_store(&c->state, MARK);
}

void epd_refresh_counter_full_done(epd_refresh_counter_t *c)
{
    atomic_store(&c->state, 0);
}

bool epd_refresh_counter_due(const epd_refresh_counter_t *c, uint32_t every)
{
    return (atomic_load(&c->state) & ~MARK) >= every;
}

uint32_t epd_refresh_counter_get(const epd_refresh_counter_t *c)
{
    return atomic_load(&c->state) & ~MARK;
}
