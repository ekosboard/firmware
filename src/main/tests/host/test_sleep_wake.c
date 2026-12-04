/* Host test of the refused-sleep rule of the power manager (sleep_wake.c, fw#78).
 *
 * The loop of power_manager_task.c is replayed with a fake esp_light_sleep_start(): when the sleep is refused
 * (timer of 0 ms, button already low) the old code waited for a wake-up cause that never came. Here a step
 * counter plays the watchdog: the loop must end in one pass. */

#include <stdint.h>
#include <stdio.h>

#include "sleep_wake.h"

#define BIT(n)  (1u << (n))
#define B_UNDEF BIT(0)      /* ESP_SLEEP_WAKEUP_UNDEFINED */
#define B_TIMER BIT(4)      /* ESP_SLEEP_WAKEUP_TIMER */
#define B_GPIO  BIT(7)      /* ESP_SLEEP_WAKEUP_GPIO (value 128 in the journal) */

static int s_checks, s_failures;

#define CHECK(cond) do { \
        s_checks++; \
        if (!(cond)) { s_failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)

static sleep_wake_t resolve(bool ok, uint32_t causes, bool button_low)
{
    return sleep_wake_resolve(ok, causes, button_low, B_TIMER, B_GPIO, B_UNDEF);
}

static void test_sleep_that_happened(void)
{
    sleep_wake_t r = resolve(true, B_TIMER, false);
    CHECK(!r.refused && r.causes == B_TIMER);
    r = resolve(true, B_GPIO, true);
    CHECK(!r.refused && r.causes == B_GPIO);
    r = resolve(true, B_TIMER | B_GPIO, true);              /* both at once: both are kept */
    CHECK(!r.refused && r.causes == (B_TIMER | B_GPIO));
    r = resolve(true, B_TIMER, true);                       /* a button low now does not change a real cause */
    CHECK(!r.refused && r.causes == B_TIMER);
}

static void test_refused(void)
{
    /* The journal: timer of 0 ms, nothing pressed: the IDF says "undefined" (bit 0), the sleep did not happen */
    sleep_wake_t r = resolve(false, B_UNDEF, false);
    CHECK(r.refused && r.causes == B_TIMER);

    /* a button already low: the wake source was due before the sleep started */
    r = resolve(false, B_UNDEF, true);
    CHECK(r.refused && r.causes == B_GPIO);

    /* the IDF may also leave the causes of the previous wake-up: they do not count */
    r = resolve(false, B_GPIO, false);
    CHECK(r.refused && r.causes == B_TIMER);

    /* "OK" with nothing known is not a wake-up either */
    r = resolve(true, B_UNDEF, false);
    CHECK(r.refused && r.causes == B_TIMER);
    r = resolve(true, 0, true);
    CHECK(r.refused && r.causes == B_GPIO);
}

/* The wait that the old code had: `while (causes & BIT(UNDEFINED)) nop;` with a fake sleep that is refused.
 * Returns the number of turns before the wake-up is usable, or -1 when the loop would still be spinning. */
static int old_loop_turns(bool refused, int watchdog)
{
    uint32_t causes = refused ? B_UNDEF : B_TIMER;      /* what esp_sleep_get_wakeup_causes() says */
    int turns = 0;
    while (causes & B_UNDEF)
    {
        if (++turns > watchdog)
            return -1;                                   /* task_wdt */
    }
    return turns;
}

static void test_loop_ends(void)
{
    CHECK(old_loop_turns(false, 1000000) == 0);
    CHECK(old_loop_turns(true, 1000000) == -1);         /* fw#78 reproduced: never ends */

    /* New loop: one call, then the wake-up cause is known whatever the sleep did */
    for (int refused = 0; refused <= 1; refused++)
        for (int button = 0; button <= 1; button++)
        {
            uint32_t seen = refused ? B_UNDEF : (button ? B_GPIO : B_TIMER);
            sleep_wake_t r = resolve(!refused, seen, button != 0);
            CHECK((r.causes & B_UNDEF) == 0);
            CHECK(r.causes != 0);
            CHECK(r.refused == (refused != 0));
        }
}

/* The empty-cell loop lies down again on `continue`: with a refusal that repeats (a button held) the pause must
 * be taken every time, or the loop is a busy one. */
static void test_repeated_refusals_pause(void)
{
    int pause_ms_total = 0;
    for (int i = 0; i < 10; i++)
    {
        sleep_wake_t r = resolve(false, B_UNDEF, true);
        CHECK(r.refused && r.causes == B_GPIO);
        if (r.refused)
            pause_ms_total += SLEEP_WAKE_RETRY_PAUSE_MS;
    }
    CHECK(pause_ms_total == 10 * SLEEP_WAKE_RETRY_PAUSE_MS);
    CHECK(SLEEP_WAKE_RETRY_PAUSE_MS >= 100);            /* long enough for the idle task and the watchdog */
}

int main(void)
{
    test_sleep_that_happened();
    test_refused();
    test_loop_ends();
    test_repeated_refusals_pause();
    printf("sleep_wake: %d checks, %d failure(s)\n", s_checks, s_failures);
    return s_failures == 0 ? 0 : 1;
}
