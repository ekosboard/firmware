/* Host test of touch_window.c: the delays, the cap, the touches that do not count, what the window offers. Build and run: run.sh. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "touch_window.h"

static int g_checks, g_fail;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint64_t g_rng = 88172645463325252ull;
static uint32_t rnd(uint32_t n)       /* xorshift64, 0..n-1 */
{
    g_rng ^= g_rng << 13; g_rng ^= g_rng >> 7; g_rng ^= g_rng << 17;
    return (uint32_t)(g_rng % n);
}

static void test_offers(void)
{
    /* Only the network on demand, nothing else: the HTTP server and the configuration screen are not offered */
    CHECK(touch_window_offers(TOUCH_WINDOW_CAUSE_TOUCH) == TOUCH_WINDOW_OFFER_WIFI_ON_DEMAND);
    CHECK((touch_window_offers(TOUCH_WINDOW_CAUSE_TOUCH) & ~TOUCH_WINDOW_OFFER_WIFI_ON_DEMAND) == 0);
    CHECK(touch_window_offers((touch_window_cause_t)99) == 0);
    CHECK(TOUCH_WINDOW_OFFER_WIFI_ON_DEMAND == 0x01u);
}

static void test_open(void)
{
    touch_window_t w;

    touch_window_open(&w, 5000, 30000, 300000);
    CHECK(w.idle_ms == 30000 && w.max_ms == 300000);
    CHECK(w.start_ms == 5000 && w.last_touch_ms == 5000);
    CHECK(w.touches == 0 && w.ignored == 0);

    /* A delay under the minimum, or none: the default */
    touch_window_open(&w, 0, 0, 300000);
    CHECK(w.idle_ms == TOUCH_WINDOW_IDLE_MS_DEFAULT);
    touch_window_open(&w, 0, TOUCH_WINDOW_IDLE_MS_MIN - 1, 300000);
    CHECK(w.idle_ms == TOUCH_WINDOW_IDLE_MS_DEFAULT);
    touch_window_open(&w, 0, TOUCH_WINDOW_IDLE_MS_MIN, 300000);
    CHECK(w.idle_ms == TOUCH_WINDOW_IDLE_MS_MIN);

    /* A cap under the delay makes no sense: it is at least the delay (and the default when that is bigger) */
    touch_window_open(&w, 0, 60000, 10000);
    CHECK(w.idle_ms == 60000 && w.max_ms == TOUCH_WINDOW_MAX_MS_DEFAULT);
    touch_window_open(&w, 0, 500000, 10000);
    CHECK(w.idle_ms == 500000 && w.max_ms == 500000);
    touch_window_open(&w, 0, 30000, 30000);                 /* equal is allowed */
    CHECK(w.max_ms == 30000);
    touch_window_open(&w, 0, 30000, 0);
    CHECK(w.max_ms == TOUCH_WINDOW_MAX_MS_DEFAULT);

    /* Opening again forgets the last window */
    touch_window_open(&w, 100, 30000, 300000);
    touch_window_touch(&w, 5000, false);
    touch_window_touch(&w, 6000, true);
    touch_window_open(&w, 9000, 30000, 300000);
    CHECK(w.touches == 0 && w.ignored == 0 && w.last_touch_ms == 9000 && w.start_ms == 9000);
}

static void test_idle(void)
{
    touch_window_t w;

    /* No touch at all: the opening counts as one */
    touch_window_open(&w, 1000, 30000, 300000);
    CHECK(touch_window_state(&w, 1000) == TOUCH_WINDOW_GOING);
    CHECK(touch_window_state(&w, 30999) == TOUCH_WINDOW_GOING);
    CHECK(touch_window_state(&w, 31000) == TOUCH_WINDOW_END_IDLE);
    CHECK(touch_window_state(&w, 31001) == TOUCH_WINDOW_END_IDLE);
    CHECK(touch_window_remaining_ms(&w, 1000) == 30000);
    CHECK(touch_window_remaining_ms(&w, 20000) == 11000);
    CHECK(touch_window_remaining_ms(&w, 30999) == 1);
    CHECK(touch_window_remaining_ms(&w, 31000) == 0);

    /* A touch starts the delay again */
    CHECK(touch_window_touch(&w, 20000, false));
    CHECK(w.touches == 1 && w.last_touch_ms == 20000);
    CHECK(touch_window_state(&w, 49999) == TOUCH_WINDOW_GOING);
    CHECK(touch_window_state(&w, 50000) == TOUCH_WINDOW_END_IDLE);
    CHECK(touch_window_remaining_ms(&w, 20000) == 30000);

    /* Another, close to the end */
    CHECK(touch_window_touch(&w, 49999, false));
    CHECK(touch_window_state(&w, 50000) == TOUCH_WINDOW_GOING);
    CHECK(touch_window_state(&w, 79998) == TOUCH_WINDOW_GOING);
    CHECK(touch_window_state(&w, 79999) == TOUCH_WINDOW_END_IDLE);
    CHECK(w.touches == 2);

    /* A sample that arrives late (a time before the last touch) does not shorten the delay */
    CHECK(touch_window_touch(&w, 40000, false));
    CHECK(w.last_touch_ms == 49999 && w.touches == 3);
    CHECK(touch_window_state(&w, 79998) == TOUCH_WINDOW_GOING);
    CHECK(touch_window_state(&w, 79999) == TOUCH_WINDOW_END_IDLE);
}

static void test_refresh_noise(void)
{
    touch_window_t w;

    touch_window_open(&w, 0, 30000, 300000);
    CHECK(!touch_window_touch(&w, 10000, true));            /* seen while the e-paper refreshed: not a touch */
    CHECK(!touch_window_touch(&w, 20000, true));
    CHECK(w.ignored == 2 && w.touches == 0 && w.last_touch_ms == 0);
    CHECK(touch_window_state(&w, 29999) == TOUCH_WINDOW_GOING);
    CHECK(touch_window_state(&w, 30000) == TOUCH_WINDOW_END_IDLE);      /* the noise did not keep it open */

    CHECK(touch_window_touch(&w, 25000, false));
    CHECK(w.touches == 1 && w.ignored == 2);
    CHECK(touch_window_state(&w, 54999) == TOUCH_WINDOW_GOING);
}

static void test_cap(void)
{
    touch_window_t w;

    /* Touches every 10 s: the delay never ends, the cap does, exactly */
    touch_window_open(&w, 1000, 30000, 300000);
    for (int64_t t = 11000; t < 301000; t += 10000)
    {
        CHECK(touch_window_touch(&w, t, false));
        CHECK(touch_window_state(&w, t) == TOUCH_WINDOW_GOING);
    }
    CHECK(touch_window_state(&w, 300999) == TOUCH_WINDOW_GOING);
    CHECK(touch_window_state(&w, 301000) == TOUCH_WINDOW_END_MAX);
    CHECK(touch_window_state(&w, 400000) == TOUCH_WINDOW_END_MAX);
    CHECK(touch_window_remaining_ms(&w, 301000) == 0);

    /* The cap beats the delay when both are due at once */
    touch_window_open(&w, 0, 30000, 30000);
    CHECK(touch_window_state(&w, 29999) == TOUCH_WINDOW_GOING);
    CHECK(touch_window_state(&w, 30000) == TOUCH_WINDOW_END_MAX);

    /* A touch at the last millisecond does not move the cap */
    touch_window_open(&w, 0, 30000, 100000);
    touch_window_touch(&w, 99999, false);
    CHECK(touch_window_state(&w, 99999) == TOUCH_WINDOW_GOING);
    CHECK(touch_window_remaining_ms(&w, 99999) == 1);       /* the cap, not the 30 s of the delay */
    CHECK(touch_window_state(&w, 100000) == TOUCH_WINDOW_END_MAX);

    /* The remaining time is the nearer of the two ends */
    touch_window_open(&w, 0, 30000, 100000);
    touch_window_touch(&w, 85000, false);
    CHECK(touch_window_remaining_ms(&w, 85000) == 15000);   /* the cap */
    touch_window_open(&w, 0, 30000, 100000);
    touch_window_touch(&w, 10000, false);
    CHECK(touch_window_remaining_ms(&w, 10000) == 30000);   /* the delay */
}

static void test_clock(void)
{
    touch_window_t w;

    /* A clock that reads before the opening (it must not happen with esp_timer; the window must not break if it does) */
    touch_window_open(&w, 50000, 30000, 300000);
    CHECK(touch_window_state(&w, 0) == TOUCH_WINDOW_GOING);
    CHECK(touch_window_remaining_ms(&w, 0) == 30000);
    CHECK(touch_window_state(&w, -1000000) == TOUCH_WINDOW_GOING);

    /* A window opened at a large time (the board has been up for days) */
    const int64_t big = 200ll * 24 * 3600 * 1000;
    touch_window_open(&w, big, 30000, 300000);
    CHECK(touch_window_state(&w, big + 29999) == TOUCH_WINDOW_GOING);
    CHECK(touch_window_state(&w, big + 30000) == TOUCH_WINDOW_END_IDLE);
    CHECK(touch_window_remaining_ms(&w, big + 1) == 29999);
}

static void test_strings(void)
{
    CHECK(strcmp(touch_window_state_str(TOUCH_WINDOW_GOING), "going") == 0);
    CHECK(strcmp(touch_window_state_str(TOUCH_WINDOW_END_IDLE), "no touch for a while") == 0);
    CHECK(strcmp(touch_window_state_str(TOUCH_WINDOW_END_MAX), "time cap") == 0);
    CHECK(strcmp(touch_window_state_str((touch_window_state_t)9), "?") == 0);
}

/* A model written another way: the window as a list of the touches that counted. */
static void test_random(void)
{
    for (int it = 0; it < 3000; it++)
    {
        const uint32_t idle = TOUCH_WINDOW_IDLE_MS_MIN + rnd(60000);
        const uint32_t max = idle + rnd(400000);
        const int64_t start = (int64_t)rnd(1000000);
        touch_window_t w;
        touch_window_open(&w, start, idle, max);

        int64_t counted[64]; int nc = 0;
        counted[nc++] = start;                              /* the opening */
        int64_t t = start;
        for (int step = 0; step < 40; step++)
        {
            t += rnd(2 * idle);
            const bool refreshing = rnd(3) == 0;
            const bool before_end = touch_window_state(&w, t) == TOUCH_WINDOW_GOING;
            const bool counts = touch_window_touch(&w, t, refreshing);
            CHECK(counts == !refreshing);
            if (before_end && counts && nc < 64)
                counted[nc++] = t;
            if (!before_end)
                break;                                      /* the window has ended: the runner stops looking at touches */

            /* The model: the end of the delay is the latest counted touch + idle, the end of the cap is start + max */
            int64_t last = counted[0];
            for (int i = 1; i < nc; i++)
                if (counted[i] > last)
                    last = counted[i];
            const int64_t probe = t + (int64_t)rnd(2 * idle);
            touch_window_state_t expect = TOUCH_WINDOW_GOING;
            if (probe - start >= (int64_t)max)
                expect = TOUCH_WINDOW_END_MAX;
            else if (probe - last >= (int64_t)idle)
                expect = TOUCH_WINDOW_END_IDLE;
            CHECK(touch_window_state(&w, probe) == expect);

            /* Waiting for `remaining` without a touch ends the window exactly there, not a millisecond before */
            const uint32_t rem = touch_window_remaining_ms(&w, t);
            CHECK(rem > 0);
            CHECK(touch_window_state(&w, t + rem - 1) == TOUCH_WINDOW_GOING);
            CHECK(touch_window_state(&w, t + rem) != TOUCH_WINDOW_GOING);
            CHECK(touch_window_remaining_ms(&w, t + rem) == 0);
        }
    }
}

int main(void)
{
    test_offers();
    test_open();
    test_idle();
    test_refresh_noise();
    test_cap();
    test_clock();
    test_strings();
    test_random();
    printf("touch_window: %d checks, %d failures\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
