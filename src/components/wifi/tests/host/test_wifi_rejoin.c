/* Host test of the station's retry policy during a configuration window (wifi_rejoin_policy.c, ekos-firmware#72).
 *
 * The decision code is the real one. Around it, a MODEL of what event.c and wifi_rejoin.c do with it, written from
 * those files: a router that goes away and comes back, the driver (a scan lasts 2.4 s, a lost link is noticed after
 * 6 s), the retry budget of the event handler (5 retries, then the attempt has failed), the setup access point, a
 * network switch, and the timer. The model is not the firmware: that the real handler behaves like it is read in
 * event.c and was checked on a board (see PLAN.md of the change), this test says what the policy does with it.
 *
 * `rejoin` false replays the firmware before the change (no timer): the control that shows the board stays off the
 * network after the router is back, the behaviour reported in #72. */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "wifi_rejoin_policy.h"

static int s_checks, s_failures;
static bool s_verbose;      /* ./test -v: the timeline of the main scenario */

#define CHECK(cond) do { \
        s_checks++; \
        if (!(cond)) { s_failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)

#define SCAN_MS         2400    /* one esp_wifi_connect(): the scan of the channels, then the answer */
#define BEACON_LOSS_MS  6000    /* the router goes away, the driver notices after this long */
#define MAX_RETRY       5       /* WIFI_STA_MAX_RETRY */
#define MAX_ROUNDS      64

typedef struct {
    uint64_t            now;
    bool                rejoin;         /* the new code (false: the code before the change) */
    bool                router_up;
    bool                loss_pending;   /* the router went away while the link was up: the driver has not noticed yet */
    uint64_t            router_down_at; /* when */

    /* the driver and the link */
    bool                started;
    wifi_rejoin_link_t  link;
    bool                associated;
    int                 retry_num;      /* s_retry_num of event.c */
    bool                scanning;
    uint64_t            scan_end;

    /* what keeps the station idle or busy */
    bool                ap_open;
    bool                hold;
    bool                switching;

    /* wifi_rejoin.c */
    wifi_rejoin_t       rj;
    uint64_t            timer_at;       /* 0 = no timer */

    /* what the test reads */
    int                 scans;          /* esp_wifi_connect() calls, the handler's retries included */
    int                 rounds;         /* the ones of the timer */
    uint64_t            round_at[MAX_ROUNDS];
    uint64_t            failed_at;      /* last time the handler gave up */
    uint64_t            first_failed_at;/* first time */
    uint64_t            connected_at;   /* last GOT_IP */
    int                 timer_fires;
} world_t;

static wifi_rejoin_ctx_t ctx_of(const world_t *w)
{
    wifi_rejoin_ctx_t c = {
        .sta_started = w->started,
        .setup_ap = w->ap_open || w->hold,
        .switching = w->switching,
        .associated = w->associated,
        .link = w->link,
    };
    return c;
}

static void arm(world_t *w, uint32_t ms)
{
    w->timer_at = ms ? w->now + ms : 0;
}

static void driver_connect(world_t *w)
{
    w->scanning = true;
    w->scan_end = w->now + SCAN_MS;
    w->scans++;
}

static void on_got_ip(world_t *w)
{
    w->retry_num = 0;
    w->link = WIFI_REJOIN_LINK_CONNECTED;
    w->associated = true;
    w->connected_at = w->now;
    w->loss_pending = false;
    if (w->rejoin)
    {
        wifi_rejoin_connected(&w->rj);
        w->timer_at = 0;
    }
}

/* WIFI_EVENT_STA_DISCONNECTED in event.c */
static void on_disconnected(world_t *w)
{
    if (w->link == WIFI_REJOIN_LINK_CONNECTED)
        w->link = WIFI_REJOIN_LINK_CONNECTING;      /* wifi_link_note_disconnect() */
    w->associated = false;

    if (w->hold)
        return;
    if (w->switching)
    {
        w->retry_num = 0;
        return;
    }
    if (w->retry_num < MAX_RETRY)
    {
        driver_connect(w);
        w->retry_num++;
    }
    else
    {
        w->retry_num = 0;
        w->link = WIFI_REJOIN_LINK_FAILED;
        w->failed_at = w->now;
        if (w->first_failed_at == 0)
            w->first_failed_at = w->now;
        if (w->rejoin)
        {
            const wifi_rejoin_ctx_t c = ctx_of(w);
            const uint32_t ms = wifi_rejoin_failed(&w->rj, &c);
            if (ms)
                arm(w, ms);
        }
    }
}

/* the timer callback of wifi_rejoin.c */
static void timer_fire(world_t *w)
{
    const wifi_rejoin_ctx_t c = ctx_of(w);
    const wifi_rejoin_step_t step = wifi_rejoin_timer(&w->rj, &c);

    w->timer_at = 0;
    w->timer_fires++;
    if (step.action == WIFI_REJOIN_TRY)
    {
        if (w->rounds < MAX_ROUNDS)
            w->round_at[w->rounds] = w->now;
        w->rounds++;
        w->retry_num = MAX_RETRY;       /* wifi_event_single_attempt(): one scan, no retries of the handler */
        w->link = WIFI_REJOIN_LINK_CONNECTING;
        driver_connect(w);
    }
    if (step.next_ms)
        arm(w, step.next_ms);
    else
        CHECK(step.action == WIFI_REJOIN_STOP);
}

static void window(world_t *w, bool open)
{
    if (!w->rejoin)
        return;
    const wifi_rejoin_ctx_t c = ctx_of(w);
    arm(w, wifi_rejoin_window(&w->rj, open, &c));
}

static void world_init(world_t *w, bool rejoin)
{
    memset(w, 0, sizeof(*w));
    w->rejoin = rejoin;
    w->router_up = true;
    w->started = true;
    w->link = WIFI_REJOIN_LINK_CONNECTED;
    w->associated = true;
    wifi_rejoin_init(&w->rj);
}

/* One step of 100 ms. */
static void tick(world_t *w)
{
    w->now += 100;

    if (w->scanning && w->now >= w->scan_end)
    {
        w->scanning = false;
        if (w->router_up)
            on_got_ip(w);
        else
            on_disconnected(w);     /* reason 201, no AP found */
    }
    if (w->loss_pending && w->now >= w->router_down_at + BEACON_LOSS_MS)
    {
        w->loss_pending = false;
        on_disconnected(w);         /* beacon timeout */
    }
    if (w->timer_at && w->now >= w->timer_at)
        timer_fire(w);
}

static void run_until(world_t *w, uint64_t t_ms)
{
    while (w->now < t_ms)
        tick(w);
}

static void router(world_t *w, bool up)
{
    w->router_up = up;
    if (!up && w->link == WIFI_REJOIN_LINK_CONNECTED)
    {
        w->loss_pending = true;
        w->router_down_at = w->now;
    }
}

#define S(x) ((uint64_t)(x) * 1000)

static void test_delay(void)
{
    CHECK(wifi_rejoin_delay_ms(0) == 30000);
    CHECK(wifi_rejoin_delay_ms(1) == 60000);
    CHECK(wifi_rejoin_delay_ms(2) == 120000);
    CHECK(wifi_rejoin_delay_ms(3) == 120000);
    CHECK(wifi_rejoin_delay_ms(100) == 120000);
    CHECK(wifi_rejoin_delay_ms(UINT32_MAX) == 120000);
    for (uint32_t i = 0; i < 40; i++)
        CHECK(wifi_rejoin_delay_ms(i) >= WIFI_REJOIN_FIRST_MS && wifi_rejoin_delay_ms(i) <= WIFI_REJOIN_MAX_MS);
}

/* The report of #72: the board is in the config state, connected; the router is switched off for 10 minutes. */
static void test_router_back_during_window(void)
{
    world_t old, now;

    world_init(&old, false);
    window(&old, true);
    run_until(&old, S(300));
    router(&old, false);
    run_until(&old, S(900));
    router(&old, true);
    run_until(&old, S(3600));
    CHECK(old.link == WIFI_REJOIN_LINK_FAILED);         /* control: the old code never comes back */
    CHECK(old.scans == MAX_RETRY);                      /* 5 retries after the loss, then nothing for the 45 minutes left */

    world_init(&now, true);
    window(&now, true);
    CHECK(now.timer_at == 0);                           /* connected: no timer, no wake-up for nothing */
    run_until(&now, S(300));
    router(&now, false);
    run_until(&now, S(900));
    CHECK(now.link == WIFI_REJOIN_LINK_FAILED);
    CHECK(now.timer_at != 0);
    const int rounds_in_outage = now.rounds;
    router(&now, true);
    const uint64_t back_at = now.now;
    run_until(&now, S(3600));
    CHECK(now.link == WIFI_REJOIN_LINK_CONNECTED);
    /* back at most one longest delay plus one scan after the router */
    CHECK(now.connected_at > back_at && now.connected_at <= back_at + WIFI_REJOIN_MAX_MS + SCAN_MS + 200);
    CHECK(now.timer_at == 0);                           /* the timer is gone once the link is back */
    CHECK(now.rounds == rounds_in_outage + 1);          /* one more round: the one that joined */

    if (s_verbose)
    {
        printf("router off at 300 s, on at 900 s; the handler gave up at %.1f s\n", (double)now.first_failed_at / 1000.0);
        for (int i = 0; i < now.rounds && i < MAX_ROUNDS; i++)
            printf("  round %d at %.1f s\n", i + 1, (double)now.round_at[i] / 1000.0);
        printf("  back on the network at %.1f s (%.1f s after the router)\n", (double)now.connected_at / 1000.0,
               (double)(now.connected_at - back_at) / 1000.0);
    }

    /* slow and bounded: 600 s of outage cost a handful of single scans, never a tight loop */
    CHECK(rounds_in_outage >= 4 && rounds_in_outage <= 8);
    CHECK(now.scans == MAX_RETRY + now.rounds);
    for (int i = 1; i < now.rounds && i < MAX_ROUNDS; i++)
    {
        const uint64_t gap = now.round_at[i] - now.round_at[i - 1];
        CHECK(gap >= S(60) - 200);                      /* never closer than the second delay (the first is 30 s) */
        CHECK(gap <= S(120) + 200);
    }
    CHECK(now.round_at[0] >= now.first_failed_at + S(30) - 200 && now.round_at[0] <= now.first_failed_at + S(30) + 200);
}

static void test_window_closes(void)
{
    world_t w;

    world_init(&w, true);
    window(&w, true);
    run_until(&w, S(300));
    router(&w, false);
    run_until(&w, S(500));
    CHECK(w.rounds >= 1);
    window(&w, false);                                  /* CONFIG_EXIT */
    CHECK(w.timer_at == 0);
    const int rounds = w.rounds;
    router(&w, true);
    run_until(&w, S(2000));
    CHECK(w.rounds == rounds);                          /* nothing after the window */
    CHECK(w.timer_at == 0);
    CHECK(w.link == WIFI_REJOIN_LINK_FAILED);           /* the cycle that follows tries the saved network, not this module */

    /* a failure after the window ended does not arm */
    const wifi_rejoin_ctx_t c = ctx_of(&w);
    CHECK(wifi_rejoin_failed(&w.rj, &c) == 0);
}

static void test_setup_access_point(void)
{
    /* setup access point open with the station on hold: a board that never joined, or a press with no network */
    world_t w;
    world_init(&w, true);
    w.link = WIFI_REJOIN_LINK_FAILED;
    w.associated = false;
    w.ap_open = true;
    w.hold = true;
    window(&w, true);
    CHECK(w.timer_at == 0);
    run_until(&w, S(3600));
    CHECK(w.rounds == 0 && w.scans == 0);

    /* access point still open, the app released the hold with PUT /wifi/connect, the attempt failed */
    world_init(&w, true);
    w.ap_open = true;
    w.hold = false;
    window(&w, true);
    run_until(&w, S(100));
    router(&w, false);
    run_until(&w, S(3600));
    CHECK(w.link == WIFI_REJOIN_LINK_FAILED);
    CHECK(w.rounds == 0);                               /* the access point is open: the station stays as it is */
    CHECK(w.timer_at == 0);

    /* the access point opens while a timer is armed (nothing opens it in a window today; the policy must still hold) */
    world_init(&w, true);
    window(&w, true);
    router(&w, false);
    run_until(&w, S(40));
    CHECK(w.timer_at != 0);
    w.ap_open = true;
    w.hold = true;
    run_until(&w, S(400));
    CHECK(w.rounds == 0);
    CHECK(w.timer_at == 0);                             /* the timer disarmed itself at its first fire */
}

static void test_window_opens_on_a_lost_link(void)
{
    /* CONFIG_BEGIN_POST_UPDATE with the router away, or CONFIG_BEGIN_ISR with no access point to open */
    world_t w;
    world_init(&w, true);
    w.link = WIFI_REJOIN_LINK_FAILED;
    w.associated = false;
    w.router_up = false;
    window(&w, true);
    CHECK(w.timer_at == S(30));
    run_until(&w, S(100));
    router(&w, true);
    const uint64_t back_at = w.now;
    run_until(&w, S(400));
    CHECK(w.link == WIFI_REJOIN_LINK_CONNECTED);
    CHECK(w.connected_at <= back_at + WIFI_REJOIN_MAX_MS + SCAN_MS + 200);
    CHECK(w.timer_at == 0);

    /* the same with the radio not started: nothing to do */
    world_init(&w, true);
    w.link = WIFI_REJOIN_LINK_FAILED;
    w.started = false;
    window(&w, true);
    CHECK(w.timer_at == 0);

    /* an attempt still running when the window opens: the failure arms it, not the opening */
    world_init(&w, true);
    w.link = WIFI_REJOIN_LINK_CONNECTING;
    window(&w, true);
    CHECK(w.timer_at == 0);
    const wifi_rejoin_ctx_t c = ctx_of(&w);
    CHECK(wifi_rejoin_failed(&w.rj, &c) == WIFI_REJOIN_FIRST_MS);
    CHECK(wifi_rejoin_failed(&w.rj, &c) == 0);          /* armed already: one timer, not two */
}

static void test_short_blip(void)
{
    /* the router is away for less time than the handler's retries last: they join again, this module does nothing */
    world_t w;
    world_init(&w, true);
    window(&w, true);
    run_until(&w, S(300));
    router(&w, false);
    run_until(&w, S(303));
    router(&w, true);
    run_until(&w, S(600));
    CHECK(w.link == WIFI_REJOIN_LINK_CONNECTED);
    CHECK(w.rounds == 0 && w.timer_at == 0 && w.timer_fires == 0);
}

static void test_linked_without_address(void)
{
    /* the watchdog called the attempt failed (no address yet) but the station is linked: lwIP's DHCP client goes on */
    world_t w;
    world_init(&w, true);
    w.link = WIFI_REJOIN_LINK_FAILED;
    w.associated = true;
    w.router_up = false;                                /* so that a wrong round would be visible as a scan */
    window(&w, true);
    run_until(&w, S(3600));
    CHECK(w.rounds == 0 && w.scans == 0);
    CHECK(w.timer_at != 0);                             /* still looking at it, every 2 minutes at most */
    CHECK(w.timer_fires >= 3600 / 120 - 1 && w.timer_fires <= 3600 / 30);

    /* the link drops: the first round comes at the next fire */
    w.associated = false;
    run_until(&w, S(3600) + S(130));
    CHECK(w.rounds >= 1);
}

static void test_switching(void)
{
    world_t w;
    world_init(&w, true);
    w.link = WIFI_REJOIN_LINK_FAILED;
    w.associated = false;
    w.router_up = false;
    w.switching = true;
    window(&w, true);
    run_until(&w, S(1000));
    CHECK(w.rounds == 0 && w.scans == 0);
    w.switching = false;
    run_until(&w, S(1000) + S(130));
    CHECK(w.rounds >= 1);
}

static void test_flapping(void)
{
    /* the backoff starts again once the link has been back: the second outage waits 30 s again */
    world_t w;
    world_init(&w, true);
    window(&w, true);

    run_until(&w, S(300));
    router(&w, false);
    run_until(&w, S(900));
    router(&w, true);
    run_until(&w, S(1100));
    CHECK(w.link == WIFI_REJOIN_LINK_CONNECTED);
    CHECK(w.rj.tries == 0);

    const int rounds_before = w.rounds;
    router(&w, false);
    run_until(&w, S(1100) + S(25));                     /* lost at 6 s, 5 retries of 2.4 s: given up at about 18 s */
    CHECK(w.link == WIFI_REJOIN_LINK_FAILED);
    CHECK(w.rounds == rounds_before);
    const uint64_t given_up_at = w.failed_at;
    run_until(&w, S(1100) + S(200));
    CHECK(w.rounds > rounds_before);
    const uint64_t first = w.round_at[rounds_before];
    CHECK(first >= given_up_at + S(30) - 200 && first <= given_up_at + S(30) + 200);   /* 30 s again, not 120 s */
    if (w.rounds > rounds_before + 1)
    {
        const uint64_t second = w.round_at[rounds_before + 1];
        CHECK(second >= first + S(60) - 200 && second <= first + S(60) + 200);
    }
}

static void test_stopped_and_stray_timer(void)
{
    world_t w;
    world_init(&w, true);
    window(&w, true);
    router(&w, false);
    run_until(&w, S(60));
    CHECK(w.timer_at != 0);

    wifi_rejoin_stopped(&w.rj);                         /* clean_stop_wifi() */
    const wifi_rejoin_ctx_t c = ctx_of(&w);
    CHECK(wifi_rejoin_failed(&w.rj, &c) == 0);
    CHECK(wifi_rejoin_timer(&w.rj, &c).action == WIFI_REJOIN_STOP);   /* a timer that fires after that */
    CHECK(!w.rj.armed && !w.rj.window_open && w.rj.tries == 0);

    /* reopening the window starts the backoff over */
    w.link = WIFI_REJOIN_LINK_FAILED;
    w.associated = false;
    const wifi_rejoin_ctx_t lost = ctx_of(&w);
    CHECK(wifi_rejoin_window(&w.rj, true, &lost) == WIFI_REJOIN_FIRST_MS);
    w.rj.tries = 2;
    CHECK(wifi_rejoin_window(&w.rj, true, &lost) == WIFI_REJOIN_FIRST_MS);
    CHECK(w.rj.tries == 0);
}

/* The decisions of one timer fire, one context at a time. */
static void test_timer_decisions(void)
{
    wifi_rejoin_t r;
    wifi_rejoin_ctx_t c = { .sta_started = true, .link = WIFI_REJOIN_LINK_FAILED };

    wifi_rejoin_init(&r);
    CHECK(wifi_rejoin_window(&r, true, &c) == WIFI_REJOIN_FIRST_MS);

    /* an attempt is running (the 5 retries of the handler, a PUT /wifi/connect): wait, same delay, no round counted */
    c.link = WIFI_REJOIN_LINK_CONNECTING;
    wifi_rejoin_step_t st = wifi_rejoin_timer(&r, &c);
    CHECK(st.action == WIFI_REJOIN_WAIT && st.next_ms == WIFI_REJOIN_FIRST_MS && r.tries == 0 && r.armed);
    c.link = WIFI_REJOIN_LINK_IDLE;
    st = wifi_rejoin_timer(&r, &c);
    CHECK(st.action == WIFI_REJOIN_WAIT && r.tries == 0 && r.armed);

    /* lost: a round, and the next delay is the second one */
    c.link = WIFI_REJOIN_LINK_FAILED;
    st = wifi_rejoin_timer(&r, &c);
    CHECK(st.action == WIFI_REJOIN_TRY && st.next_ms == 60000 && r.tries == 1 && r.armed);
    st = wifi_rejoin_timer(&r, &c);
    CHECK(st.action == WIFI_REJOIN_TRY && st.next_ms == 120000 && r.tries == 2);
    st = wifi_rejoin_timer(&r, &c);
    CHECK(st.action == WIFI_REJOIN_TRY && st.next_ms == 120000 && r.tries == 3);

    /* joined by itself: stop, and the next loss starts at 30 s again */
    c.link = WIFI_REJOIN_LINK_CONNECTED;
    st = wifi_rejoin_timer(&r, &c);
    CHECK(st.action == WIFI_REJOIN_STOP && st.next_ms == 0 && !r.armed && r.tries == 0);
    c.link = WIFI_REJOIN_LINK_FAILED;
    CHECK(wifi_rejoin_failed(&r, &c) == WIFI_REJOIN_FIRST_MS);

    /* a timer that fires although nothing asked for it (the window closed and reopened, the link came back between the
     * decision and the arming): never a round */
    wifi_rejoin_init(&r);
    r.window_open = true;
    st = wifi_rejoin_timer(&r, &c);
    CHECK(st.action == WIFI_REJOIN_STOP && r.tries == 0);

    /* the radio stopped under an armed timer */
    CHECK(wifi_rejoin_failed(&r, &c) == WIFI_REJOIN_FIRST_MS);
    c.sta_started = false;
    st = wifi_rejoin_timer(&r, &c);
    CHECK(st.action == WIFI_REJOIN_STOP && !r.armed);
}

int main(int argc, char **argv)
{
    s_verbose = argc > 1 && strcmp(argv[1], "-v") == 0;
    test_delay();
    test_router_back_during_window();
    test_window_closes();
    test_setup_access_point();
    test_window_opens_on_a_lost_link();
    test_short_blip();
    test_linked_without_address();
    test_switching();
    test_flapping();
    test_stopped_and_stray_timer();
    test_timer_decisions();

    printf("wifi_rejoin: %d checks, %d failures\n", s_checks, s_failures);
    return s_failures ? 1 : 0;
}
