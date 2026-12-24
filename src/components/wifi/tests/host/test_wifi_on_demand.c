/* Host test of wifi_on_demand.c: the offer of the network a touch window makes to the widgets. Build and run: run-on-demand.sh. */
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#include "wifi_on_demand.h"

static int g_checks, g_fail;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static int g_started;
static bool g_start_result = true;
static bool start_a(void) { g_started++; return g_start_result; }
static int g_started_b;
static bool start_b(void) { g_started_b++; return true; }

static void test_closed(void)
{
    /* Nobody offers the network: nothing is counted, nothing is called */
    CHECK(!wifi_on_demand_is_open());
    CHECK(!wifi_on_demand_acquire());
    CHECK(wifi_on_demand_users() == 0);
    wifi_on_demand_release();                       /* a release without an acquire takes nothing away */
    CHECK(wifi_on_demand_users() == 0);
    wifi_on_demand_close();                         /* closing a closed offer is nothing */
    CHECK(!wifi_on_demand_is_open());
    wifi_on_demand_open(NULL);                      /* an offer with nothing behind it is not an offer */
    CHECK(!wifi_on_demand_is_open());
    CHECK(!wifi_on_demand_acquire());
}

static void test_cycle(void)
{
    g_started = 0; g_start_result = true;
    wifi_on_demand_open(start_a);
    CHECK(wifi_on_demand_is_open());
    CHECK(g_started == 0);                          /* the offer alone starts nothing */

    CHECK(wifi_on_demand_acquire());
    CHECK(g_started == 1 && wifi_on_demand_users() == 1);
    CHECK(wifi_on_demand_acquire());                /* a second widget: start() again (it is idempotent on the other side) */
    CHECK(g_started == 2 && wifi_on_demand_users() == 2);
    wifi_on_demand_release();
    CHECK(wifi_on_demand_users() == 1);

    /* The window ends: no new user, the one that is there goes on until it releases */
    wifi_on_demand_close();
    CHECK(!wifi_on_demand_is_open());
    CHECK(!wifi_on_demand_acquire());
    CHECK(g_started == 2);                          /* a refused acquire does not start the station */
    CHECK(wifi_on_demand_users() == 1);
    wifi_on_demand_release();
    CHECK(wifi_on_demand_users() == 0);
    wifi_on_demand_release();
    CHECK(wifi_on_demand_users() == 0);             /* never below zero */
}

static void test_start_refused(void)
{
    g_started = 0; g_start_result = false;
    wifi_on_demand_open(start_a);
    CHECK(!wifi_on_demand_acquire());               /* the station could not be brought up: not a user */
    CHECK(g_started == 1);
    CHECK(wifi_on_demand_users() == 0);
    g_start_result = true;
    CHECK(wifi_on_demand_acquire());
    CHECK(wifi_on_demand_users() == 1);
    wifi_on_demand_release();
    wifi_on_demand_close();
}

static void test_reopen(void)
{
    g_started = 0; g_started_b = 0; g_start_result = true;
    wifi_on_demand_open(start_a);
    wifi_on_demand_open(start_b);                   /* the offer of an earlier window that was never closed is replaced */
    CHECK(wifi_on_demand_acquire());
    CHECK(g_started == 0 && g_started_b == 1);
    wifi_on_demand_release();
    wifi_on_demand_close();
    wifi_on_demand_open(start_a);                   /* and an offer can be made again after a close */
    CHECK(wifi_on_demand_is_open());
    CHECK(wifi_on_demand_acquire() && g_started == 1);
    wifi_on_demand_release();
    wifi_on_demand_close();
    CHECK(wifi_on_demand_users() == 0);
}

/* ---- the widgets are other tasks: the window closes while they ask */
static atomic_int g_closed;                         /* set after close() has returned */
static atomic_long g_late;                          /* acquires that succeeded after close() had returned */
static atomic_long g_got;
static atomic_bool g_go;

static bool start_quick(void) { return true; }

static void *widget(void *arg)
{
    (void)arg;
    while (!atomic_load(&g_go)) { }
    for (int i = 0; i < 200000; i++)
    {
        const int closed_before = atomic_load(&g_closed);
        if (wifi_on_demand_acquire())
        {
            atomic_fetch_add(&g_got, 1);
            if (closed_before)
                atomic_fetch_add(&g_late, 1);
            wifi_on_demand_release();
        }
    }
    return NULL;
}

static void test_threads(void)
{
    int bad = 0;
    for (int round = 0; round < 8 && !bad; round++)
    {
        enum { N = 4 };
        pthread_t th[N];
        atomic_store(&g_closed, 0); atomic_store(&g_late, 0); atomic_store(&g_got, 0); atomic_store(&g_go, false);
        wifi_on_demand_open(start_quick);
        for (int i = 0; i < N; i++)
            pthread_create(&th[i], NULL, widget, NULL);
        atomic_store(&g_go, true);

        for (volatile int spin = 0; spin < 20000 * (round + 1); spin++) { }
        wifi_on_demand_close();
        atomic_store(&g_closed, 1);

        /* What the window does: wait for the users, then stop the station. No user may appear after that. */
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        while (wifi_on_demand_users() != 0)
        {
            clock_gettime(CLOCK_MONOTONIC, &t1);
            if (t1.tv_sec - t0.tv_sec >= 5)
                break;                              /* a user that never releases: the check below fails, the test does not hang */
        }
        bad = wifi_on_demand_users() != 0;
        CHECK(wifi_on_demand_users() == 0);
        for (int i = 0; i < N; i++)
            pthread_join(th[i], NULL);
        CHECK(atomic_load(&g_late) == 0);
        CHECK(wifi_on_demand_users() == 0);
    }
}

int main(void)
{
    test_closed();
    test_cycle();
    test_start_refused();
    test_reopen();
    test_threads();
    printf("wifi_on_demand: %d checks, %d failures\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
