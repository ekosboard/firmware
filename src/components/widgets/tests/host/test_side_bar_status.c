/* Host test of side_bar_status.c: the two flags of the alert box and the way the bar is asked to read them again.
 * Exit status 0 = every check passed. */
#include "side_bar_status.h"

#include <stdio.h>

static int g_fail;
static int g_checks;

#define CHECK(cond) do { g_checks++; if (!(cond)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static int g_calls;
static void listener(void) { g_calls++; }

static void test_flags(void)
{
    /* nothing is known at the start: no gear, no alert */
    CHECK(!side_bar_status_config());
    CHECK(!side_bar_status_sync_failed());

    side_bar_status_set_config(true);
    CHECK(side_bar_status_config());
    CHECK(!side_bar_status_sync_failed());          /* independent */
    side_bar_status_set_sync_failed(true);
    CHECK(side_bar_status_config());
    CHECK(side_bar_status_sync_failed());
    side_bar_status_set_config(false);
    CHECK(!side_bar_status_config());
    CHECK(side_bar_status_sync_failed());           /* the failure stays until a synchronisation succeeds */
    side_bar_status_set_sync_failed(false);
    CHECK(!side_bar_status_sync_failed());
}

static void test_refresh(void)
{
    g_calls = 0;
    side_bar_status_refresh();                      /* nobody listens (the bar is not drawn): nothing happens */
    CHECK(g_calls == 0);

    side_bar_status_set_listener(listener);
    side_bar_status_refresh();
    CHECK(g_calls == 1);
    side_bar_status_set_config(true);               /* a flag alone asks for nothing: the bar reads at its next refresh */
    side_bar_status_set_sync_failed(true);
    CHECK(g_calls == 1);
    side_bar_status_refresh();
    side_bar_status_refresh();
    CHECK(g_calls == 3);

    side_bar_status_set_listener(NULL);             /* the bar is erased */
    side_bar_status_refresh();
    CHECK(g_calls == 3);
    side_bar_status_set_config(false);
    side_bar_status_set_sync_failed(false);
}

int main(void)
{
    test_flags();
    test_refresh();

    printf("side_bar_status: %d checks, %d failures\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
