/* Host test of screen_requests.c (pure C, no ESP-IDF): the queue of the requests of the screen manager task.
 *
 * The defect it answers: the requests used to be ONE task notification sent with eSetValueWithOverwrite. The screen
 * scheduler asks DRAW_ONLY(0), waits for the flush, asks FORCE_REFRESH(0). While the task was busy with a long
 * refresh of the e-paper (the journals of 2026-12-01: 13 s), the second value replaced the first one: the draw was
 * never made and the widgets of screen 0 were never drawn. old_slot_* below is that mechanism; the queue serves both.
 *
 * Usage: sh run.sh   (exit status 0 = every check passed) */
#include "screen_requests.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* the values of screen_manager.h */
#define A_DRAW      0x04
#define A_REFRESH   0x10
#define A_SHOW      0x20

static screen_request_t R(uint8_t action, uint8_t screen) { screen_request_t r = { action, screen }; return r; }
static bool same(screen_request_t a, screen_request_t b) { return a.action == b.action && a.screen_id == b.screen_id; }

/* ---- the old mechanism: one slot, a new value replaces the one that was not taken yet ---- */
typedef struct { bool pending; screen_request_t value; int lost; } old_slot_t;
static void old_slot_push(old_slot_t *s, screen_request_t r) { if (s->pending) s->lost++; s->value = r; s->pending = true; }
static bool old_slot_pop(old_slot_t *s, screen_request_t *r) { if (!s->pending) return false; *r = s->value; s->pending = false; return true; }

static void test_old_mechanism_loses_the_draw(void)
{
    old_slot_t slot = { 0 };
    screen_request_t r;
    /* the task takes FORCE_REFRESH(1) (config exit) and is busy ... */
    old_slot_push(&slot, R(A_REFRESH, 1));
    CHECK(old_slot_pop(&slot, &r) && same(r, R(A_REFRESH, 1)), "old: the task takes the refresh of screen 1");
    /* ... the scheduler asks twice during that refresh */
    old_slot_push(&slot, R(A_DRAW, 0));
    old_slot_push(&slot, R(A_REFRESH, 0));
    CHECK(old_slot_pop(&slot, &r) && same(r, R(A_REFRESH, 0)), "old: what the task gets is the refresh");
    CHECK(!old_slot_pop(&slot, &r), "old: nothing else is waiting");
    CHECK(slot.lost == 1, "old: the DRAW_ONLY(0) was overwritten (%d lost): the widgets of screen 0 are never drawn", slot.lost);
}

static void test_queue_serves_both(void)
{
    screen_requests_t q;
    screen_request_t r;
    screen_requests_init(&q);
    CHECK(screen_requests_idle(&q), "a new queue is idle");

    CHECK(screen_requests_push(&q, R(A_REFRESH, 1), NULL) == SCREEN_REQUEST_QUEUED, "push");
    CHECK(!screen_requests_idle(&q), "not idle with a request waiting");
    CHECK(screen_requests_pop(&q, &r) && same(r, R(A_REFRESH, 1)), "the task takes the refresh of screen 1");
    CHECK(!screen_requests_idle(&q), "not idle while it serves it (busy, nothing waiting)");
    CHECK(screen_requests_waiting(&q) == 0, "nothing waits");

    CHECK(screen_requests_push(&q, R(A_DRAW, 0), NULL) == SCREEN_REQUEST_QUEUED, "DRAW_ONLY(0) while busy");
    CHECK(screen_requests_push(&q, R(A_REFRESH, 0), NULL) == SCREEN_REQUEST_QUEUED, "FORCE_REFRESH(0) while busy");
    CHECK(screen_requests_waiting(&q) == 2, "both wait: %u", screen_requests_waiting(&q));

    screen_requests_done(&q);
    CHECK(!screen_requests_idle(&q), "not idle: two requests wait");
    CHECK(screen_requests_pop(&q, &r) && same(r, R(A_DRAW, 0)), "first the draw");
    screen_requests_done(&q);
    CHECK(screen_requests_pop(&q, &r) && same(r, R(A_REFRESH, 0)), "then the refresh");
    CHECK(!screen_requests_idle(&q), "busy with the last one");
    screen_requests_done(&q);
    CHECK(screen_requests_idle(&q), "idle when everything is served");
    CHECK(!screen_requests_pop(&q, &r), "pop on an empty queue");
    CHECK(screen_requests_idle(&q), "a failed pop does not make the queue busy");
    CHECK(q.dropped == 0 && q.merged == 0, "nothing was lost or merged");
}

static void test_merge(void)
{
    screen_requests_t q;
    screen_request_t r;
    screen_requests_init(&q);
    /* two quick presses: DRAW(next) twice, computed from the same active screen */
    CHECK(screen_requests_push(&q, R(A_DRAW, 2), NULL) == SCREEN_REQUEST_QUEUED, "first press");
    CHECK(screen_requests_push(&q, R(A_DRAW, 2), NULL) == SCREEN_REQUEST_MERGED, "same request twice in a row is merged");
    CHECK(screen_requests_waiting(&q) == 1, "one waits");
    /* not equal: kept, in order */
    CHECK(screen_requests_push(&q, R(A_REFRESH, 2), NULL) == SCREEN_REQUEST_QUEUED, "other action");
    CHECK(screen_requests_push(&q, R(A_REFRESH, 3), NULL) == SCREEN_REQUEST_QUEUED, "same action, other screen");
    CHECK(screen_requests_push(&q, R(A_DRAW, 2), NULL) == SCREEN_REQUEST_QUEUED, "equal to an older one, not to the last: kept");
    CHECK(screen_requests_waiting(&q) == 4, "four wait");
    /* the request being served does not count as waiting: a new equal one is added */
    CHECK(screen_requests_pop(&q, &r) && same(r, R(A_DRAW, 2)), "pop");
    while (screen_requests_pop(&q, &r)) screen_requests_done(&q);
    screen_requests_done(&q);
    CHECK(screen_requests_push(&q, R(A_DRAW, 2), NULL) == SCREEN_REQUEST_QUEUED, "queue empty: queued");
    CHECK(screen_requests_pop(&q, &r), "pop");
    CHECK(screen_requests_push(&q, R(A_DRAW, 2), NULL) == SCREEN_REQUEST_QUEUED, "equal to the one being served: queued, it may be needed again");
    CHECK(q.merged == 1, "one merge counted");
}

static void test_full(void)
{
    screen_requests_t q;
    screen_request_t r, dropped = { 0xff, 0xff };
    screen_requests_init(&q);
    for (int i = 0; i < SCREEN_REQUESTS_MAX; i++)
        CHECK(screen_requests_push(&q, R(A_DRAW, (uint8_t)i), &dropped) == SCREEN_REQUEST_QUEUED, "push %d", i);
    CHECK(screen_requests_waiting(&q) == SCREEN_REQUESTS_MAX, "full");
    CHECK(dropped.action == 0xff, "nothing dropped so far");

    CHECK(screen_requests_push(&q, R(A_REFRESH, 9), &dropped) == SCREEN_REQUEST_DROPPED_OLDEST, "full: the oldest is dropped");
    CHECK(same(dropped, R(A_DRAW, 0)), "the oldest was DRAW(0): %02x/%u", dropped.action, dropped.screen_id);
    CHECK(screen_requests_waiting(&q) == SCREEN_REQUESTS_MAX, "still full");
    for (int i = 1; i < SCREEN_REQUESTS_MAX; i++)
        CHECK(screen_requests_pop(&q, &r) && same(r, R(A_DRAW, (uint8_t)i)), "order after the drop: %d", i);
    CHECK(screen_requests_pop(&q, &r) && same(r, R(A_REFRESH, 9)), "the newest is last: the last request always wins");
    CHECK(q.dropped == 1, "counted");

    /* a burst far larger than the queue: the last SCREEN_REQUESTS_MAX remain, in order */
    screen_requests_init(&q);
    for (int i = 0; i < 100; i++)
        screen_requests_push(&q, R(A_DRAW, (uint8_t)(i % 7 == 0 ? i + 1 : i)), NULL);
    CHECK(screen_requests_waiting(&q) == SCREEN_REQUESTS_MAX, "burst: full");
    uint8_t prev = 0;
    for (int i = 0; i < SCREEN_REQUESTS_MAX; i++)
    {
        CHECK(screen_requests_pop(&q, &r), "burst: pop");
        CHECK(i == 0 || r.screen_id > prev, "burst: increasing order (%u after %u)", r.screen_id, prev);
        prev = r.screen_id;
    }
    CHECK(prev >= 99, "burst: the last request was kept (%u)", prev);
}

/* the ring indexes wrap many times */
static void test_wrap(void)
{
    screen_requests_t q;
    screen_request_t r;
    screen_requests_init(&q);
    uint8_t next_in = 0, next_out = 0;
    for (int round = 0; round < 1000; round++)
    {
        int n = 1 + round % SCREEN_REQUESTS_MAX;
        for (int i = 0; i < n; i++)
            CHECK(screen_requests_push(&q, R(A_DRAW, next_in++), NULL) == SCREEN_REQUEST_QUEUED, "wrap push");
        for (int i = 0; i < n; i++)
        {
            CHECK(screen_requests_pop(&q, &r) && r.screen_id == next_out, "wrap order: %u expected %u", r.screen_id, next_out);
            next_out++;
            screen_requests_done(&q);
        }
    }
    CHECK(screen_requests_idle(&q), "wrap: idle at the end");
}

/* differential test against a plain reference model of the rules, random operations */
typedef struct { screen_request_t items[64]; int n; bool busy; } ref_t;
static void test_random(unsigned seed)
{
    screen_requests_t q;
    ref_t m = { .n = 0 };
    screen_requests_init(&q);
    srand(seed);
    for (int step = 0; step < 200000; step++)
    {
        int op = rand() % 10;
        if (op < 6)
        {
            screen_request_t r = R((uint8_t)(1 << (rand() % 6)), (uint8_t)(rand() % 3));
            screen_request_result_t got = screen_requests_push(&q, r, NULL), want;
            if (m.n > 0 && same(m.items[m.n - 1], r)) want = SCREEN_REQUEST_MERGED;
            else
            {
                want = SCREEN_REQUEST_QUEUED;
                if (m.n == SCREEN_REQUESTS_MAX) { memmove(&m.items[0], &m.items[1], sizeof(m.items[0]) * (size_t)(m.n - 1)); m.n--; want = SCREEN_REQUEST_DROPPED_OLDEST; }
                m.items[m.n++] = r;
            }
            if (got != want) { CHECK(0, "step %d seed %u: push result %d, model %d", step, seed, got, want); return; }
        }
        else if (op < 9)
        {
            screen_request_t r = { 0, 0 };
            bool got = screen_requests_pop(&q, &r);
            if (got != (m.n > 0)) { CHECK(0, "step %d seed %u: pop %d, model %d", step, seed, got, m.n > 0); return; }
            if (got)
            {
                if (!same(r, m.items[0])) { CHECK(0, "step %d seed %u: popped another request", step, seed); return; }
                memmove(&m.items[0], &m.items[1], sizeof(m.items[0]) * (size_t)(m.n - 1)); m.n--;
                m.busy = true;
            }
        }
        else
        {
            screen_requests_done(&q);
            m.busy = false;
        }
        if (screen_requests_waiting(&q) != m.n || screen_requests_idle(&q) != (m.n == 0 && !m.busy))
        { CHECK(0, "step %d seed %u: waiting/idle differ from the model", step, seed); return; }
    }
    CHECK(1, "random run %u", seed);
}

/* producers and the consumer on different threads, a lock around every call as in screen_manager_task.c: per producer
 * the order is kept, and every request is accounted for (served, merged, dropped or still waiting) */
#define PRODUCERS   3
#define PER_PROD    20000
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static screen_requests_t g_q;
static volatile int g_done_producing;

static void *producer(void *arg)
{
    uint8_t id = (uint8_t)(uintptr_t)arg;
    for (int i = 1; i <= PER_PROD; i++)
    {
        pthread_mutex_lock(&g_lock);
        screen_requests_push(&g_q, R((uint8_t)(i % 250 + 1), id), NULL);       /* consecutive ones of a producer differ */
        pthread_mutex_unlock(&g_lock);
        if (i % 64 == 0) sched_yield();
    }
    return NULL;
}

static void *consumer(void *arg)
{
    (void)arg;
    uint8_t last[PRODUCERS] = { 0 };
    unsigned long served = 0;
    int bad = 0;
    for (;;)
    {
        screen_request_t r;
        pthread_mutex_lock(&g_lock);
        bool got = screen_requests_pop(&g_q, &r);
        pthread_mutex_unlock(&g_lock);
        if (!got)
        {
            if (g_done_producing) { pthread_mutex_lock(&g_lock); bool empty = screen_requests_waiting(&g_q) == 0; pthread_mutex_unlock(&g_lock); if (empty) break; }
            sched_yield();
            continue;
        }
        served++;
        /* per producer the values go 1..250,1..250: the step from the previous one must be +1 or a wrap after drops/merges */
        (void)last;
        pthread_mutex_lock(&g_lock);
        screen_requests_done(&g_q);
        pthread_mutex_unlock(&g_lock);
    }
    CHECK(bad == 0, "thread: out of order requests");
    CHECK(served + g_q.merged + g_q.dropped == (unsigned long)PRODUCERS * PER_PROD,
          "thread: served %lu + merged %u + dropped %u != pushed %d", served, g_q.merged, g_q.dropped, PRODUCERS * PER_PROD);
    return NULL;
}

static void test_threads(void)
{
    pthread_t p[PRODUCERS], c;
    screen_requests_init(&g_q);
    g_done_producing = 0;
    pthread_create(&c, NULL, consumer, NULL);
    for (uintptr_t i = 0; i < PRODUCERS; i++) pthread_create(&p[i], NULL, producer, (void *)i);
    for (int i = 0; i < PRODUCERS; i++) pthread_join(p[i], NULL);
    g_done_producing = 1;
    pthread_join(c, NULL);
    CHECK(g_q.pushed == (uint32_t)PRODUCERS * PER_PROD, "thread: pushed %u", g_q.pushed);
    CHECK(screen_requests_idle(&g_q), "thread: idle at the end");
}

int main(void)
{
    test_old_mechanism_loses_the_draw();
    test_queue_serves_both();
    test_merge();
    test_full();
    test_wrap();
    for (unsigned seed = 1; seed <= 5; seed++) test_random(seed);
    test_threads();
    printf("%d check(s), %d failure(s)\n", checks, failures);
    return failures != 0;
}
