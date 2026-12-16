/* Host test of epd_refresh_counter.c: the count of partial refreshes between two full ones. */
#include "epd_refresh_counter.h"

#include <pthread.h>
#include <stdio.h>

static int failures, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define EVERY 50

static void test_basic(void)
{
    epd_refresh_counter_t c; epd_refresh_counter_init(&c);
    uint32_t n = 99;
    CHECK(epd_refresh_counter_get(&c) == 0 && !epd_refresh_counter_due(&c, EVERY), "initial state");
    for (int i = 1; i <= EVERY - 1; i++) {
        CHECK(epd_refresh_counter_partial(&c, &n) && n == (uint32_t)i, "partial %d -> %u", i, n);
        CHECK(!epd_refresh_counter_due(&c, EVERY), "due too early at %d", i);
    }
    CHECK(epd_refresh_counter_partial(&c, &n) && n == EVERY, "50th");
    CHECK(epd_refresh_counter_due(&c, EVERY), "due at 50");
    /* reading does not change anything, however many times */
    for (int i = 0; i < 10; i++) (void)epd_refresh_counter_due(&c, EVERY);
    CHECK(epd_refresh_counter_get(&c) == EVERY, "due() must only read");
    /* nobody consumed it (a long config session): it keeps counting, still due */
    for (int i = 0; i < 100; i++) epd_refresh_counter_partial(&c, NULL);
    CHECK(epd_refresh_counter_get(&c) == EVERY + 100 && epd_refresh_counter_due(&c, EVERY), "keeps counting");
    /* the full refresh: clear, then its redraw flush, then done */
    epd_refresh_counter_cleared(&c);
    CHECK(epd_refresh_counter_get(&c) == 0 && !epd_refresh_counter_due(&c, EVERY), "clear -> 0");
    CHECK(!epd_refresh_counter_partial(&c, &n) && n == 0, "the redraw after a clear is not counted");
    CHECK(epd_refresh_counter_partial(&c, &n) && n == 1, "the next one is counted");
    epd_refresh_counter_full_done(&c);
    CHECK(epd_refresh_counter_get(&c) == 0, "full_done -> 0");
}

static void test_full_refresh_flow(void)
{
    /* clear(), redraw flushed, full_done(): the mark must not survive and swallow a real partial */
    epd_refresh_counter_t c; epd_refresh_counter_init(&c);
    for (int i = 0; i < 7; i++) epd_refresh_counter_partial(&c, NULL);
    epd_refresh_counter_cleared(&c);
    epd_refresh_counter_partial(&c, NULL);   /* redraw, swallowed */
    epd_refresh_counter_full_done(&c);
    uint32_t n;
    CHECK(epd_refresh_counter_partial(&c, &n) && n == 1, "after a full refresh the first partial is 1");
    /* clear without any flush after it, then full_done (lv_refr_now flushed nothing) */
    epd_refresh_counter_cleared(&c);
    epd_refresh_counter_full_done(&c);
    CHECK(epd_refresh_counter_partial(&c, &n) && n == 1, "a mark left by a clear without redraw is removed by full_done");
    /* two clears in a row: still one swallowed redraw */
    epd_refresh_counter_cleared(&c);
    epd_refresh_counter_cleared(&c);
    CHECK(!epd_refresh_counter_partial(&c, NULL) && epd_refresh_counter_partial(&c, &n) && n == 1, "two clears");
}

static void test_saturation(void)
{
    epd_refresh_counter_t c; epd_refresh_counter_init(&c);
    atomic_store(&c.state, 0x7FFFFFFEu);
    uint32_t n;
    CHECK(epd_refresh_counter_partial(&c, &n) && n == 0x7FFFFFFEu, "saturates");
    CHECK(epd_refresh_counter_due(&c, 255), "due when saturated");
}

/* concurrency: the flush (LVGL task) increments, the update manager reads, a third context counts too */
static epd_refresh_counter_t shared;
static volatile int stop_reader;
static unsigned long reads_wrong;
#define PER_THREAD 200000

static void *incr(void *arg) { (void)arg; for (int i = 0; i < PER_THREAD; i++) epd_refresh_counter_partial(&shared, NULL); return NULL; }
static void *reader(void *arg)
{
    (void)arg;
    uint32_t last = 0;
    while (!stop_reader) {
        uint32_t v = epd_refresh_counter_get(&shared);
        if (v < last || v > 3 * PER_THREAD) reads_wrong++;  /* it only goes up here */
        last = v;
        (void)epd_refresh_counter_due(&shared, EVERY);
    }
    return NULL;
}

static void test_concurrent(void)
{
    epd_refresh_counter_init(&shared);
    pthread_t a, b, d, r;
    pthread_create(&r, NULL, reader, NULL);
    pthread_create(&a, NULL, incr, NULL);
    pthread_create(&b, NULL, incr, NULL);
    pthread_create(&d, NULL, incr, NULL);
    pthread_join(a, NULL); pthread_join(b, NULL); pthread_join(d, NULL);
    stop_reader = 1;
    pthread_join(r, NULL);
    CHECK(epd_refresh_counter_get(&shared) == 3 * PER_THREAD, "no increment lost: %u", epd_refresh_counter_get(&shared));
    CHECK(reads_wrong == 0, "%lu reads went backwards", reads_wrong);
}

/* the scenario of the request: the counter rises in the flush, the periodic cycle reads and asks */
static void test_scenarios(void)
{
    epd_refresh_counter_t c; epd_refresh_counter_init(&c);
    int full_refreshes = 0;
    /* 120 scheduled cycles: each flushes once, then the cycle reads; a due read asks for a full refresh */
    for (int cycle = 0; cycle < 120; cycle++) {
        epd_refresh_counter_partial(&c, NULL);
        if (epd_refresh_counter_due(&c, EVERY)) {
            full_refreshes++;
            epd_refresh_counter_cleared(&c);          /* FORCE_REFRESH: clear() ... */
            epd_refresh_counter_partial(&c, NULL);    /* ... redraw flush (swallowed) ... */
            epd_refresh_counter_full_done(&c);        /* ... lvgl_force_refresh_screen ends */
        }
    }
    CHECK(full_refreshes == 2, "120 cycles -> 2 full refreshes, got %d", full_refreshes);
    CHECK(epd_refresh_counter_get(&c) == 20, "20 left, got %u", epd_refresh_counter_get(&c));

    /* 200 taps (flushes) in a config session, no scheduled cycle: no full refresh in the middle,
     * one at the next cycle, then back to 0 */
    epd_refresh_counter_init(&c);
    int started = 0;
    for (int tap = 0; tap < 200; tap++) epd_refresh_counter_partial(&c, NULL); /* the flush never starts one */
    CHECK(epd_refresh_counter_get(&c) == 200, "taps counted");
    if (epd_refresh_counter_due(&c, EVERY)) { started++; epd_refresh_counter_cleared(&c); epd_refresh_counter_partial(&c, NULL); epd_refresh_counter_full_done(&c); }
    CHECK(started == 1 && epd_refresh_counter_get(&c) == 0, "one full refresh at the next cycle, count 0");
}

int main(void)
{
    test_basic();
    test_full_refresh_flow();
    test_saturation();
    test_concurrent();
    test_scenarios();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
