#include "wifi_on_demand.h"

#include <stddef.h>

/* One word holds both the offer and the users (a user is a task: bits 0..30 are never all used), so that "is it still open?" and "one more user" are one atomic step: a widget that gets in
 * is always counted before close() returns, and the window then waits for it. Bit 31: the offer is open; bits 0..30: the users. */
#define OPEN_BIT    0x80000000u
#define USERS_MASK  0x7FFFFFFFu

static uint32_t s_state;                            /* OPEN_BIT | users */
static wifi_on_demand_start_fn s_start;             /* set before OPEN_BIT is, read after it is seen */

/* An offer that was never closed is replaced: start is stored before the open bit is (re)set, and both old and new are valid to call. */
void wifi_on_demand_open(wifi_on_demand_start_fn start)
{
    if (start == NULL)
        return;
    __atomic_store_n(&s_start, start, __ATOMIC_SEQ_CST);
    __atomic_fetch_or(&s_state, OPEN_BIT, __ATOMIC_SEQ_CST);
}

void wifi_on_demand_close(void)
{
    __atomic_fetch_and(&s_state, ~OPEN_BIT, __ATOMIC_SEQ_CST);
}

bool wifi_on_demand_is_open(void)
{
    return (__atomic_load_n(&s_state, __ATOMIC_SEQ_CST) & OPEN_BIT) != 0;
}

bool wifi_on_demand_acquire(void)
{
    uint32_t cur = __atomic_load_n(&s_state, __ATOMIC_SEQ_CST);
    do {
        if ((cur & OPEN_BIT) == 0)
            return false;
    } while (!__atomic_compare_exchange_n(&s_state, &cur, cur + 1, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST));

    wifi_on_demand_start_fn start = __atomic_load_n(&s_start, __ATOMIC_SEQ_CST);
    if (start != NULL && start())
        return true;

    /* The station could not be brought up: not a user after all */
    __atomic_fetch_sub(&s_state, 1, __ATOMIC_SEQ_CST);
    return false;
}

void wifi_on_demand_release(void)
{
    uint32_t cur = __atomic_load_n(&s_state, __ATOMIC_SEQ_CST);
    do {
        if ((cur & USERS_MASK) == 0)
            return;                                 /* a release without an acquire: nothing to take away */
    } while (!__atomic_compare_exchange_n(&s_state, &cur, cur - 1, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST));
}

uint32_t wifi_on_demand_users(void)
{
    return __atomic_load_n(&s_state, __ATOMIC_SEQ_CST) & USERS_MASK;
}
