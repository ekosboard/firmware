/* Host test of the pure battery logic (battery_logic.c). Build and run with run.sh.
 *
 * With no bench supply, this is what shows that the rules behave: the table, the median, the tiers
 * with their N readings and their hysteresis, the USB rule, the panel, the OTA rule, the boot decision. */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "battery_logic.h"

static int s_checks;
static int s_failures;

#define CHECK(cond) do { \
        s_checks++; \
        if (!(cond)) { \
            s_failures++; \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

#define CHECK_NEAR(a, b, eps) CHECK(fabsf((float)(a) - (float)(b)) <= (eps))

/* The values of the Kconfig (data_providers/Kconfig.projbuild) */
static battery_cfg_t cfg(void)
{
    battery_cfg_t c = {
        .eco_mv = 3600, .low_mv = 3450, .empty_mv = 3300,
        .hyst_mv = 100, .confirm_n = 3, .window = 5, .spacing_s = 60,
        .valid_min_mv = 2000, .valid_max_mv = 4600,
    };
    return c;
}

/* One wake-up every `step_s` seconds, one reading each */
typedef struct {
    battery_state_t s;
    battery_cfg_t   c;
    uint32_t        t;
    int             changes;
} sim_t;

static void sim_init(sim_t *m)
{
    battery_state_init(&m->s);
    m->c = cfg();
    m->t = 1000;
    m->changes = 0;
}

static battery_update_t wake(sim_t *m, int mv, bool usb, uint32_t step_s)
{
    m->t += step_s;
    battery_update_t u = battery_state_feed(&m->s, &m->c, m->t, mv, usb);
    if (u.changed)
        m->changes++;
    return u;
}

/* ------------------------------------------------------------------------------------------ table */

static void test_table(void)
{
    /* the points of DECHARGE-RESULTATS section 3 (first-appearance table, 60 mV steps) */
    CHECK_NEAR(battery_logic_mv_to_pct(4200), 100.0f, 0.01f);
    CHECK_NEAR(battery_logic_mv_to_pct(4100), 100.0f, 0.01f);
    CHECK_NEAR(battery_logic_mv_to_pct(3960),  76.5f, 0.01f);
    CHECK_NEAR(battery_logic_mv_to_pct(3720),  29.7f, 0.01f);
    CHECK_NEAR(battery_logic_mv_to_pct(3600),  20.8f, 0.01f);
    CHECK_NEAR(battery_logic_mv_to_pct(3480),  13.0f, 0.01f);
    CHECK_NEAR(battery_logic_mv_to_pct(3300),   5.1f, 0.01f);
    CHECK_NEAR(battery_logic_mv_to_pct(3000),   1.3f, 0.01f);

    /* between two points: the straight line (3300: 5.1, 3360: 6.1 -> 3330 is the middle) */
    CHECK_NEAR(battery_logic_mv_to_pct(3330), 5.6f, 0.01f);
    CHECK_NEAR(battery_logic_mv_to_pct(3660 - 30), (25.0f + 20.8f) / 2.0f, 0.01f);

    /* NOT floored at 3.0 V: the table goes on to 2.9 V, then 0 */
    CHECK(battery_logic_mv_to_pct(2950) > 0.0f);
    CHECK(battery_logic_mv_to_pct(2950) < battery_logic_mv_to_pct(3000));
    CHECK_NEAR(battery_logic_mv_to_pct(2900), 0.0f, 0.001f);
    CHECK_NEAR(battery_logic_mv_to_pct(2500), 0.0f, 0.001f);
    CHECK_NEAR(battery_logic_mv_to_pct(0), 0.0f, 0.001f);

    /* it falls faster than the old linear 3.0..4.2 V line: at 3.6 V that line said 50 percent */
    CHECK(battery_logic_mv_to_pct(3600) < 25.0f);

    /* monotonic over the whole range, in 1 mV steps, and always inside 0..100 */
    float prev = battery_logic_mv_to_pct(2000);
    int monotonic = 1;
    for (int mv = 2001; mv <= 4400; mv++)
    {
        float p = battery_logic_mv_to_pct(mv);
        if (p < prev - 1e-4f || p < 0.0f || p > 100.0f)
            monotonic = 0;
        prev = p;
    }
    CHECK(monotonic);
}

/* ------------------------------------------------------------------------------------------ median */

static void test_median(void)
{
    int a[] = { 3700, 3690, 3710 };
    CHECK(battery_logic_median(a, 3) == 3700);

    int b[] = { 3800, 3790, 3500, 3795, 3805 };         /* one glitch: the median does not move */
    CHECK(battery_logic_median(b, 5) == 3795);

    int c[] = { 3600, 3700 };                           /* even: mean of the two middle values */
    CHECK(battery_logic_median(c, 2) == 3650);

    int d[] = { 3333 };
    CHECK(battery_logic_median(d, 1) == 3333);
    CHECK(battery_logic_median(d, 0) == 0);
    CHECK(battery_logic_median(NULL, 3) == 0);

    /* the input is not modified */
    int e[] = { 5, 1, 4, 2, 3 };
    CHECK(battery_logic_median(e, 5) == 3);
    CHECK(e[0] == 5 && e[1] == 1 && e[4] == 3);

    /* trimmed mean: 16 ADC readings, 4 dropped on each side */
    int raw[16] = { 100, 101, 99, 100, 100, 102, 98, 100, 100, 101, 99, 100, 500, 100, 0, 100 };
    int m = battery_logic_trimmed_mean(raw, 16, 4);
    CHECK(m >= 99 && m <= 101);
    int few[3] = { 10, 30, 20 };
    CHECK(battery_logic_trimmed_mean(few, 3, 4) == 20);  /* too few to trim: the median */
}

/* ------------------------------------------------------------------------------------------ config */

static void test_cfg(void)
{
    battery_cfg_t c = cfg();
    CHECK(battery_logic_cfg_valid(&c));
    CHECK(battery_logic_mv_plausible(&c, 3700));
    CHECK(!battery_logic_mv_plausible(&c, 0));
    CHECK(!battery_logic_mv_plausible(&c, 1999));
    CHECK(!battery_logic_mv_plausible(&c, 4601));

    c = cfg(); c.low_mv = c.eco_mv;     CHECK(!battery_logic_cfg_valid(&c));   /* not ordered */
    c = cfg(); c.empty_mv = c.low_mv;   CHECK(!battery_logic_cfg_valid(&c));
    c = cfg(); c.confirm_n = 0;         CHECK(!battery_logic_cfg_valid(&c));
    c = cfg(); c.confirm_n = 6;         CHECK(!battery_logic_cfg_valid(&c));   /* N > window */
    c = cfg(); c.window = 10;           CHECK(!battery_logic_cfg_valid(&c));
    c = cfg(); c.hyst_mv = -1;          CHECK(!battery_logic_cfg_valid(&c));
    CHECK(!battery_logic_cfg_valid(NULL));

    /* one reading, no memory */
    c = cfg();
    CHECK(battery_logic_tier_down(&c, 3700) == BATTERY_TIER_NORMAL);
    CHECK(battery_logic_tier_down(&c, 3600) == BATTERY_TIER_NORMAL);   /* the threshold itself is not below it */
    CHECK(battery_logic_tier_down(&c, 3599) == BATTERY_TIER_ECO);
    CHECK(battery_logic_tier_down(&c, 3449) == BATTERY_TIER_LOW);
    CHECK(battery_logic_tier_down(&c, 3299) == BATTERY_TIER_EMPTY);
    CHECK(battery_logic_tier_up(&c, 3299) == BATTERY_TIER_EMPTY);
    CHECK(battery_logic_tier_up(&c, 3399) == BATTERY_TIER_EMPTY);       /* threshold + hysteresis */
    CHECK(battery_logic_tier_up(&c, 3400) == BATTERY_TIER_LOW);
    CHECK(battery_logic_tier_up(&c, 3550) == BATTERY_TIER_ECO);
    CHECK(battery_logic_tier_up(&c, 3700) == BATTERY_TIER_NORMAL);
}

/* ------------------------------------------------------------------------------------------ tiers */

static void test_isolated_reading_never_triggers(void)
{
    sim_t m; sim_init(&m);

    /* a cell at 3.8 V, one reading at 3.0 V in the middle: nothing happens */
    wake(&m, 3800, false, 600);
    wake(&m, 3800, false, 600);
    battery_update_t u = wake(&m, 3000, false, 600);
    CHECK(!u.changed && u.tier == BATTERY_TIER_NORMAL);
    u = wake(&m, 3800, false, 600);
    CHECK(!u.changed && u.tier == BATTERY_TIER_NORMAL);
    u = wake(&m, 3800, false, 600);
    CHECK(!u.changed && u.tier == BATTERY_TIER_NORMAL);
    CHECK(m.changes == 0);

    /* two low readings in a row are still not three */
    sim_init(&m);
    wake(&m, 3200, false, 600);
    u = wake(&m, 3200, false, 600);
    CHECK(!u.changed && u.tier == BATTERY_TIER_NORMAL);
    /* the third one is */
    u = wake(&m, 3200, false, 600);
    CHECK(u.changed && u.tier == BATTERY_TIER_EMPTY && u.prev_tier == BATTERY_TIER_NORMAL);

    /* a high reading between three low ones breaks the series: it starts again */
    sim_init(&m);
    wake(&m, 3200, false, 600);
    wake(&m, 3200, false, 600);
    u = wake(&m, 3900, false, 600);
    CHECK(!u.changed);
    u = wake(&m, 3200, false, 600);
    CHECK(!u.changed);
    u = wake(&m, 3200, false, 600);
    CHECK(!u.changed);
    u = wake(&m, 3200, false, 600);
    CHECK(u.changed && u.tier == BATTERY_TIER_EMPTY);
}

static void test_each_tier_on_its_own(void)
{
    sim_t m; sim_init(&m);
    battery_update_t u;

    /* between eco and low */
    wake(&m, 3550, false, 900); wake(&m, 3540, false, 900);
    u = wake(&m, 3530, false, 900);
    CHECK(u.changed && u.tier == BATTERY_TIER_ECO);
    CHECK(m.changes == 1);

    /* between low and empty */
    wake(&m, 3400, false, 900); wake(&m, 3390, false, 900);
    u = wake(&m, 3380, false, 900);
    CHECK(u.changed && u.tier == BATTERY_TIER_LOW && u.prev_tier == BATTERY_TIER_ECO);

    /* below empty */
    wake(&m, 3290, false, 900); wake(&m, 3280, false, 900);
    u = wake(&m, 3270, false, 900);
    CHECK(u.changed && u.tier == BATTERY_TIER_EMPTY && u.prev_tier == BATTERY_TIER_LOW);

    /* the three readings do not have to be in the same tier, only all below the threshold: LOW, EMPTY, LOW
     * all say "at least LOW", so the tier is LOW and not EMPTY */
    sim_init(&m);
    wake(&m, 3400, false, 900); wake(&m, 3250, false, 900);
    u = wake(&m, 3400, false, 900);
    CHECK(u.changed && u.tier == BATTERY_TIER_LOW);

    /* exactly at the threshold is not below it */
    sim_init(&m);
    wake(&m, 3300, false, 900); wake(&m, 3300, false, 900);
    u = wake(&m, 3300, false, 900);
    CHECK(u.tier == BATTERY_TIER_LOW);                  /* 3300 < 3450 but not < 3300 */
}

static void test_hysteresis(void)
{
    sim_t m; sim_init(&m);
    battery_update_t u;

    for (int i = 0; i < 3; i++) wake(&m, 3250, false, 900);
    CHECK(m.s.tier == BATTERY_TIER_EMPTY);

    /* the cell rebounds a little: 3.32 .. 3.39 V is above the threshold but inside the hysteresis */
    for (int i = 0; i < 6; i++)
    {
        u = wake(&m, 3399, false, 900);
        CHECK(!u.changed && u.tier == BATTERY_TIER_EMPTY);
    }

    /* two readings above threshold + hysteresis are not enough */
    wake(&m, 3500, false, 900);
    u = wake(&m, 3500, false, 900);
    CHECK(!u.changed && u.tier == BATTERY_TIER_EMPTY);
    /* the third one releases it, to LOW (3.5 V is below 3.45 + 0.1) */
    u = wake(&m, 3500, false, 900);
    CHECK(u.changed && u.tier == BATTERY_TIER_LOW && u.prev_tier == BATTERY_TIER_EMPTY);

    /* an isolated high reading does not release anything */
    sim_init(&m);
    for (int i = 0; i < 3; i++) wake(&m, 3250, false, 900);
    wake(&m, 4000, false, 900);
    u = wake(&m, 3250, false, 900);
    CHECK(m.s.tier == BATTERY_TIER_EMPTY && !u.changed);
    wake(&m, 4000, false, 900);
    u = wake(&m, 3250, false, 900);
    CHECK(m.s.tier == BATTERY_TIER_EMPTY);

    /* a cell that is fully charged and unplugged leaves every tier at once */
    sim_init(&m);
    for (int i = 0; i < 3; i++) wake(&m, 3250, false, 900);
    wake(&m, 4000, false, 900); wake(&m, 4000, false, 900);
    u = wake(&m, 4000, false, 900);
    CHECK(u.changed && u.tier == BATTERY_TIER_NORMAL && u.prev_tier == BATTERY_TIER_EMPTY);
}

static void test_spacing(void)
{
    sim_t m; sim_init(&m);

    /* three readings in the same minute are one wake-up (a timer wake, then two presses) */
    battery_update_t u = wake(&m, 3200, false, 600);
    CHECK(u.accepted);
    u = wake(&m, 3200, false, 5);
    CHECK(!u.accepted && !u.changed);
    u = wake(&m, 3200, false, 5);
    CHECK(!u.accepted && !u.changed && u.tier == BATTERY_TIER_NORMAL);
    CHECK(m.s.count == 1);

    /* a wake-up 60 s later counts */
    u = wake(&m, 3200, false, 60);
    CHECK(u.accepted);
    CHECK(m.s.count == 2);
    u = wake(&m, 3200, false, 600);
    CHECK(u.accepted && u.changed && u.tier == BATTERY_TIER_EMPTY);

    /* a clock that goes back (a new start) does not block the readings */
    battery_state_t s; battery_state_init(&s);
    battery_cfg_t c = cfg();
    battery_state_feed(&s, &c, 5000, 3700, false);
    battery_update_t b = battery_state_feed(&s, &c, 10, 3700, false);
    CHECK(b.accepted);
}

static void test_usb(void)
{
    sim_t m; sim_init(&m);
    battery_update_t u;

    for (int i = 0; i < 3; i++) wake(&m, 3250, false, 900);
    CHECK(m.s.tier == BATTERY_TIER_EMPTY);
    CHECK(battery_state_effective_tier(&m.s) == BATTERY_TIER_EMPTY);

    /* USB plugged: no tier decision, the tier goes back to NORMAL, nothing read now is kept */
    u = wake(&m, 4150, true, 900);
    CHECK(u.changed && u.tier == BATTERY_TIER_NORMAL && u.usb_changed && !u.accepted);
    CHECK(m.s.count == 0);
    CHECK(battery_state_effective_tier(&m.s) == BATTERY_TIER_NORMAL);

    /* whatever the reading says while it is plugged (here a very low one), no tier */
    for (int i = 0; i < 10; i++)
    {
        u = wake(&m, 3000, true, 900);
        CHECK(!u.changed && u.tier == BATTERY_TIER_NORMAL && !u.usb_changed);
    }
    CHECK(m.s.count == 0);

    /* unplugged on a cell that is still empty: it takes N fresh readings to say so again */
    u = wake(&m, 3250, false, 900);
    CHECK(u.usb_changed && !u.changed);
    wake(&m, 3250, false, 900);
    u = wake(&m, 3250, false, 900);
    CHECK(u.changed && u.tier == BATTERY_TIER_EMPTY);

    /* readings from before the plug do not count after it */
    sim_init(&m);
    wake(&m, 3250, false, 900); wake(&m, 3250, false, 900);
    wake(&m, 4100, true, 900);
    u = wake(&m, 3250, false, 900);
    CHECK(!u.changed);
}

static void test_implausible(void)
{
    sim_t m; sim_init(&m);
    battery_update_t u;

    /* no cell on the sense line (a board on USB without battery reads about 0, or floats): never a tier */
    for (int i = 0; i < 10; i++)
    {
        u = wake(&m, 0, false, 900);
        CHECK(!u.changed && !u.accepted && u.tier == BATTERY_TIER_NORMAL);
    }
    for (int i = 0; i < 10; i++)
    {
        u = wake(&m, 1500, false, 900);
        CHECK(!u.changed && !u.accepted);
    }
    for (int i = 0; i < 10; i++)
    {
        u = wake(&m, 5200, false, 900);
        CHECK(!u.changed && !u.accepted);
    }
    CHECK(m.s.count == 0);

    /* an implausible one in a series neither counts nor breaks it */
    wake(&m, 3250, false, 900); wake(&m, 3250, false, 900);
    u = wake(&m, 0, false, 900);
    CHECK(!u.changed && !u.accepted);
    u = wake(&m, 3250, false, 900);
    CHECK(u.changed && u.tier == BATTERY_TIER_EMPTY);
}

static void test_median_reported(void)
{
    sim_t m; sim_init(&m);
    battery_update_t u;

    wake(&m, 3800, false, 600); wake(&m, 3790, false, 600);
    wake(&m, 3500, false, 600);                          /* a glitch */
    wake(&m, 3795, false, 600);
    u = wake(&m, 3805, false, 600);
    CHECK(u.has_median && u.median_mv == 3795);
    CHECK(u.tier == BATTERY_TIER_NORMAL);

    /* the window is 5 readings: the oldest one leaves */
    u = wake(&m, 3700, false, 600);                      /* 3790 3500 3795 3805 3700 -> 3790 */
    CHECK(u.median_mv == 3790);
    u = wake(&m, 3700, false, 600);                      /* 3500 3795 3805 3700 3700 -> 3700 */
    CHECK(u.median_mv == 3700);

    /* no reading yet: no median */
    battery_state_t s; battery_state_init(&s);
    battery_cfg_t c = cfg();
    u = battery_state_feed(&s, &c, 100, 0, false);
    CHECK(!u.has_median);
}

/* A whole discharge and a rebound, with noise and glitches: three steps down, three up, nothing else. */
static uint32_t s_rng = 12345;
static int noise(int amplitude)
{
    s_rng = s_rng * 1664525u + 1013904223u;
    return (int)((s_rng >> 16) % (uint32_t)(2 * amplitude + 1)) - amplitude;
}

static void test_noisy_discharge(void)
{
    sim_t m; sim_init(&m);
    battery_tier_t order[8];
    int n_order = 0;
    battery_tier_t last = BATTERY_TIER_NORMAL;
    int glitches = 0;

    /* 4.10 V down to 3.10 V in 1 mV steps of the true voltage, a wake-up every step */
    for (int v = 4100, k = 0; v >= 3100; v -= 4, k++)
    {
        int reading = v + noise(25);                  /* +-25 mV of noise at rest */
        if (k % 17 == 5)                              /* an isolated glitch, up or down, 300 mV */
        {
            reading += (k % 2) ? -300 : +300;
            glitches++;
        }
        battery_update_t u = wake(&m, reading, false, 600);
        if (u.changed)
        {
            CHECK(u.tier > last);                     /* only ever deeper while it goes down */
            order[n_order++] = u.tier;
            last = u.tier;
        }
    }
    CHECK(glitches > 10);
    CHECK(n_order == 3);
    CHECK(order[0] == BATTERY_TIER_ECO && order[1] == BATTERY_TIER_LOW && order[2] == BATTERY_TIER_EMPTY);
    CHECK(m.changes == 3);

    /* the cell is charged again somewhere with no USB (a lab supply): 3.1 V back up to 4.1 V */
    int ups = 0;
    for (int v = 3100, k = 0; v <= 4100; v += 4, k++)
    {
        int reading = v + noise(25);
        if (k % 19 == 7)
            reading += (k % 2) ? -300 : +300;
        battery_update_t u = wake(&m, reading, false, 600);
        if (u.changed)
        {
            CHECK(u.tier < last);                     /* only ever lighter while it goes up */
            last = u.tier;
            ups++;
        }
    }
    CHECK(ups >= 1 && ups <= 3);
    CHECK(m.s.tier == BATTERY_TIER_NORMAL);
}

/* ------------------------------------------------------------------------------------------ panel */

static void test_panel(void)
{
    /* what is wanted */
    CHECK(battery_logic_panel_wanted(BATTERY_TIER_NORMAL, false) == BATTERY_PANEL_NONE);
    CHECK(battery_logic_panel_wanted(BATTERY_TIER_ECO, false) == BATTERY_PANEL_NONE);
    CHECK(battery_logic_panel_wanted(BATTERY_TIER_LOW, false) == BATTERY_PANEL_LOW);
    CHECK(battery_logic_panel_wanted(BATTERY_TIER_EMPTY, false) == BATTERY_PANEL_EMPTY);
    CHECK(battery_logic_panel_wanted(BATTERY_TIER_EMPTY, true) == BATTERY_PANEL_NONE);
    CHECK(battery_logic_panel_wanted(BATTERY_TIER_LOW, true) == BATTERY_PANEL_NONE);

    /* a screen is asked for once: the same tier at the next wake-ups asks nothing */
    sim_t m; sim_init(&m);
    battery_panel_t shown = BATTERY_PANEL_NONE;
    int shows_low = 0, shows_empty = 0, restores = 0;

    #define STEP(mv, usb) do { \
            battery_update_t u__ = wake(&m, (mv), (usb), 900); \
            battery_panel_t want__ = battery_logic_panel_wanted(battery_state_effective_tier(&m.s), (usb)); \
            battery_panel_act_t a__ = battery_logic_panel_action(shown, want__); \
            if (a__ == BATTERY_PANEL_ACT_SHOW_LOW) shows_low++; \
            if (a__ == BATTERY_PANEL_ACT_SHOW_EMPTY) shows_empty++; \
            if (a__ == BATTERY_PANEL_ACT_RESTORE) restores++; \
            if (a__ != BATTERY_PANEL_ACT_NONE) shown = want__; \
            (void)u__; \
        } while (0)

    for (int i = 0; i < 3; i++) STEP(3800, false);       /* normal */
    CHECK(shows_low == 0 && shows_empty == 0 && restores == 0);

    for (int i = 0; i < 3; i++) STEP(3400, false);       /* low: the screen once, at the third reading */
    CHECK(shows_low == 1);
    for (int i = 0; i < 10; i++) STEP(3400, false);      /* ten more wake-ups: still once */
    CHECK(shows_low == 1 && shows_empty == 0);

    for (int i = 0; i < 3; i++) STEP(3250, false);       /* empty: its screen once, the low one is replaced */
    CHECK(shows_empty == 1 && shows_low == 1);
    for (int i = 0; i < 10; i++) STEP(3250, false);
    CHECK(shows_empty == 1);

    STEP(4100, true);                                    /* USB: the widgets come back, once */
    CHECK(restores == 1);
    for (int i = 0; i < 5; i++) STEP(4150, true);
    CHECK(restores == 1);

    /* unplugged and still low: a new episode, the low screen is asked again, once */
    for (int i = 0; i < 6; i++) STEP(3400, false);
    CHECK(shows_low == 2);
    #undef STEP

    CHECK(battery_logic_panel_action(BATTERY_PANEL_LOW, BATTERY_PANEL_EMPTY) == BATTERY_PANEL_ACT_SHOW_EMPTY);
    CHECK(battery_logic_panel_action(BATTERY_PANEL_EMPTY, BATTERY_PANEL_LOW) == BATTERY_PANEL_ACT_SHOW_LOW);
    CHECK(battery_logic_panel_action(BATTERY_PANEL_NONE, BATTERY_PANEL_NONE) == BATTERY_PANEL_ACT_NONE);
}

/* ------------------------------------------------------------------------------------------ uses */

static void test_ota_and_down(void)
{
    CHECK(battery_logic_ok_for_ota(BATTERY_TIER_NORMAL, false));
    CHECK(battery_logic_ok_for_ota(BATTERY_TIER_ECO, false));
    CHECK(!battery_logic_ok_for_ota(BATTERY_TIER_LOW, false));
    CHECK(!battery_logic_ok_for_ota(BATTERY_TIER_EMPTY, false));
    CHECK(battery_logic_ok_for_ota(BATTERY_TIER_LOW, true));      /* USB: the charger carries the update */
    CHECK(battery_logic_ok_for_ota(BATTERY_TIER_EMPTY, true));

    CHECK(battery_logic_stay_down(BATTERY_TIER_EMPTY, false));
    CHECK(!battery_logic_stay_down(BATTERY_TIER_EMPTY, true));
    CHECK(!battery_logic_stay_down(BATTERY_TIER_LOW, false));
}

static void test_eco_delay(void)
{
    const uint32_t never = 0x7FFFFFFFu;
    const uint32_t hour = 3600u * 1000u;

    CHECK(battery_logic_eco_delay(BATTERY_TIER_NORMAL, 900000, 2, hour, never) == 900000);   /* normal: as is */
    CHECK(battery_logic_eco_delay(BATTERY_TIER_ECO, 900000, 2, hour, never) == 1800000);     /* eco: doubled */
    CHECK(battery_logic_eco_delay(BATTERY_TIER_LOW, 900000, 2, hour, never) == 1800000);
    CHECK(battery_logic_eco_delay(BATTERY_TIER_ECO, 900000, 3, hour, never) == 2700000);
    CHECK(battery_logic_eco_delay(BATTERY_TIER_ECO, 900000, 1, hour, never) == 900000);      /* factor 1: off */

    /* at most one more hour: a window that opens in 6 hours is not pushed to 12 */
    CHECK(battery_logic_eco_delay(BATTERY_TIER_ECO, 6u * hour, 2, hour, never) == 7u * hour);

    /* "never" stays never, and the result never reaches it */
    CHECK(battery_logic_eco_delay(BATTERY_TIER_ECO, never, 2, hour, never) == never);
    CHECK(battery_logic_eco_delay(BATTERY_TIER_ECO, 0xFFFFFFFFu, 2, hour, never) == 0xFFFFFFFFu);
    CHECK(battery_logic_eco_delay(BATTERY_TIER_ECO, never - 10, 2, hour, never) == never - 1);
    CHECK(battery_logic_eco_delay(BATTERY_TIER_ECO, 0, 2, hour, never) == 0);
}

static void test_boot(void)
{
    battery_cfg_t c = cfg();
    int low3[3]  = { 3250, 3260, 3240 };
    int one_ok[3] = { 3250, 3320, 3240 };
    int rebound[3] = { 3340, 3350, 3345 };
    int none[3]  = { 0, 0, 0 };
    int mixed[3] = { 3250, 0, 3240 };

    CHECK(battery_logic_boot_decide(&c, low3, 3, false, false) == BATTERY_BOOT_STAY_DOWN);
    CHECK(battery_logic_boot_decide(&c, low3, 3, true, false) == BATTERY_BOOT_GO);          /* USB: go */
    CHECK(battery_logic_boot_decide(&c, one_ok, 3, false, false) == BATTERY_BOOT_GO);       /* one reading above */
    CHECK(battery_logic_boot_decide(&c, none, 3, false, false) == BATTERY_BOOT_GO);         /* no cell: go */
    CHECK(battery_logic_boot_decide(&c, mixed, 3, false, false) == BATTERY_BOOT_GO);        /* doubtful line: go */
    CHECK(battery_logic_boot_decide(&c, low3, 0, false, false) == BATTERY_BOOT_GO);
    CHECK(battery_logic_boot_decide(&c, NULL, 3, false, false) == BATTERY_BOOT_GO);

    /* the rebound of a cell that rests after a brown-out: 3.34 V is above 3.30 V... */
    CHECK(battery_logic_boot_decide(&c, rebound, 3, false, false) == BATTERY_BOOT_GO);
    /* ...but when the board had been put down for an empty cell it stays down until 3.30 V + hysteresis */
    CHECK(battery_logic_boot_decide(&c, rebound, 3, false, true) == BATTERY_BOOT_STAY_DOWN);
    int recovered[3] = { 3410, 3420, 3405 };
    CHECK(battery_logic_boot_decide(&c, recovered, 3, false, true) == BATTERY_BOOT_GO);
}

/* ------------------------------------------------------------------------------------------ the cut (P3) */

static battery_cut_cfg_t cut_cfg(void)
{
    /* The values of the Kconfig: cut below 3300 mV, 3 readings, 240 s apart (the empty tier wakes every 300 s) */
    battery_cut_cfg_t c = { .cut_mv = 3300, .confirm_n = 3, .spacing_s = 240 };
    return c;
}

static battery_cut_obs_t obs(uint32_t t, int mv, bool usb)
{
    battery_cut_obs_t o = { .now_s = t, .mv = mv, .plausible = true, .usb = usb,
                            .tier = BATTERY_TIER_EMPTY, .empty_screen_shown = true };
    return o;
}

static void test_cut_cfg(void)
{
    battery_cfg_t t = cfg();
    battery_cut_cfg_t c = cut_cfg();
    CHECK(battery_cut_cfg_valid(&c, &t));
    c.cut_mv = 3250;                                    CHECK(battery_cut_cfg_valid(&c, &t));
    c.cut_mv = 3301;                                    CHECK(!battery_cut_cfg_valid(&c, &t));   /* above "empty" */
    c = cut_cfg(); c.cut_mv = 1999;                     CHECK(!battery_cut_cfg_valid(&c, &t));   /* not a cell */
    c = cut_cfg(); c.confirm_n = 0;                     CHECK(!battery_cut_cfg_valid(&c, &t));
    c = cut_cfg(); c.confirm_n = BATTERY_WINDOW_MAX + 1; CHECK(!battery_cut_cfg_valid(&c, &t));
    CHECK(!battery_cut_cfg_valid(NULL, &t));
    CHECK(!battery_cut_cfg_valid(&c, NULL));
}

static void test_cut_needs_n_spaced_readings(void)
{
    battery_cut_cfg_t c = cut_cfg();
    battery_cut_state_t s;
    battery_cut_init(&s);

    /* A reading, then two more from other wake-ups: due only at the third, never before */
    battery_cut_obs_t o = obs(1000, 3250, false);
    CHECK(!battery_cut_feed(&s, &c, &o) && s.count == 1);
    o = obs(1300, 3245, false);
    CHECK(!battery_cut_feed(&s, &c, &o) && s.count == 2);
    o = obs(1600, 3240, false);
    CHECK(battery_cut_feed(&s, &c, &o) && s.count == 3);

    /* and it stays due while the conditions hold (the gate may have said "not now") */
    o = obs(1900, 3238, false);
    CHECK(battery_cut_feed(&s, &c, &o) && s.count == 3);

    /* the very first reading never cuts, whatever N would say with N = 1 */
    battery_cut_init(&s);
    CHECK(!battery_cut_feed(&s, &c, &o));
}

static void test_cut_spacing(void)
{
    battery_cut_cfg_t c = cut_cfg();
    battery_cut_state_t s;
    battery_cut_init(&s);
    battery_cut_obs_t o;

    o = obs(1000, 3250, false);  battery_cut_feed(&s, &c, &o);
    /* a press right after the wake-up: same wake-up, not counted */
    o = obs(1010, 3250, false);  CHECK(!battery_cut_feed(&s, &c, &o) && s.count == 1);
    o = obs(1239, 3250, false);  CHECK(!battery_cut_feed(&s, &c, &o) && s.count == 1);
    o = obs(1240, 3250, false);  CHECK(!battery_cut_feed(&s, &c, &o) && s.count == 2);
    /* the reference is the last COUNTED reading, not the last one seen */
    o = obs(1300, 3250, false);  CHECK(!battery_cut_feed(&s, &c, &o) && s.count == 2);
    o = obs(1480, 3250, false);  CHECK(battery_cut_feed(&s, &c, &o) && s.count == 3);

    /* a burst of readings in one second is one reading */
    battery_cut_init(&s);
    for (int i = 0; i < 20; i++) {
        o = obs(5000, 3200, false);
        CHECK(!battery_cut_feed(&s, &c, &o));
    }
    CHECK(s.count == 1);
}

static void test_cut_resets(void)
{
    battery_cut_cfg_t c = cut_cfg();
    battery_cut_state_t s;
    battery_cut_obs_t o;

    /* two good readings, then each thing that must start the count again */
    for (int k = 0; k < 6; k++) {
        battery_cut_init(&s);
        o = obs(1000, 3250, false);  battery_cut_feed(&s, &c, &o);
        o = obs(1300, 3250, false);  battery_cut_feed(&s, &c, &o);
        CHECK(s.count == 2);

        o = obs(1600, 3250, false);
        switch (k) {
            case 0: o.usb = true; break;                                /* USB plugged */
            case 1: o.mv = 3300; break;                                 /* at the threshold: not below it */
            case 2: o.mv = 3600; break;                                 /* the cell rebounded */
            case 3: o.plausible = false; o.mv = 0; break;               /* doubtful line */
            case 4: o.tier = BATTERY_TIER_LOW; break;                   /* no longer empty */
            case 5: o.empty_screen_shown = false; break;               /* the screen is not on the e-paper */
        }
        CHECK(!battery_cut_feed(&s, &c, &o));
        CHECK(s.count == 0 && !s.has_last);
    }

    /* after a reset it takes N more readings, not one */
    battery_cut_init(&s);
    o = obs(1000, 3250, false);  battery_cut_feed(&s, &c, &o);
    o = obs(1300, 3250, false);  battery_cut_feed(&s, &c, &o);
    o = obs(1600, 3350, false);  battery_cut_feed(&s, &c, &o);          /* rebound: reset */
    o = obs(1900, 3250, false);  CHECK(!battery_cut_feed(&s, &c, &o));
    o = obs(2200, 3250, false);  CHECK(!battery_cut_feed(&s, &c, &o));
    o = obs(2500, 3250, false);  CHECK(battery_cut_feed(&s, &c, &o));
}

static void test_cut_screen_first(void)
{
    /* The wake that DRAWS the empty screen does not count: the screen is shown, held, and the cut comes at least
     * N wake-ups later. With N = 1 the cut is the next wake-up, never the one of the screen. */
    battery_cut_cfg_t c = cut_cfg();
    c.confirm_n = 1;
    battery_cut_state_t s;
    battery_cut_init(&s);

    battery_cut_obs_t o = obs(1000, 3200, false);
    o.empty_screen_shown = false;
    CHECK(!battery_cut_feed(&s, &c, &o));
    o = obs(1300, 3200, false);
    CHECK(battery_cut_feed(&s, &c, &o));
}

static void test_cut_full_discharge(void)
{
    /* The tiers and the cut together, on a cell that goes down one reading per 5 minutes: the screen is asked
     * at the wake-up where the tier turns empty, the cut comes N counted wake-ups after, and not before. */
    battery_cfg_t t = cfg();
    battery_cut_cfg_t c = cut_cfg();
    battery_state_t st;
    battery_cut_state_t cs;
    battery_state_init(&st);
    battery_cut_init(&cs);

    bool screen = false;
    int screen_at = -1, cut_at = -1;
    int mv = 3500;
    for (int i = 0; i < 60 && cut_at < 0; i++, mv -= 8)
    {
        uint32_t now = 1000u + (uint32_t)i * 300u;
        battery_update_t u = battery_state_feed(&st, &t, now, mv, false);
        battery_tier_t eff = battery_state_effective_tier(&st);
        (void)u;
        if (eff == BATTERY_TIER_EMPTY && !screen)
        {
            /* the e-paper is told once, then the monitor keeps the shown panel */
            battery_panel_act_t act = battery_logic_panel_action(BATTERY_PANEL_NONE,
                                                                battery_logic_panel_wanted(eff, false));
            CHECK(act == BATTERY_PANEL_ACT_SHOW_EMPTY);
            screen = true;
            screen_at = i;
            battery_cut_obs_t o = { .now_s = now, .mv = mv, .plausible = true, .usb = false, .tier = eff,
                                    .empty_screen_shown = false };
            CHECK(!battery_cut_feed(&cs, &c, &o));
            continue;
        }
        battery_cut_obs_t o = { .now_s = now, .mv = mv, .plausible = true, .usb = false, .tier = eff,
                                .empty_screen_shown = screen };
        if (battery_cut_feed(&cs, &c, &o))
            cut_at = i;
    }
    CHECK(screen_at > 0);
    CHECK(cut_at == screen_at + 3);                     /* three more wake-ups after the screen: 15 minutes */
}

static void test_cut_gate(void)
{
    CHECK(battery_cut_gate(true, false, false, false) == BATTERY_CUT_GO);
    CHECK(battery_cut_gate(false, false, false, false) == BATTERY_CUT_HOLD_NOT_DUE);
    CHECK(battery_cut_gate(true, true, false, false) == BATTERY_CUT_HOLD_USB);
    CHECK(battery_cut_gate(true, false, true, false) == BATTERY_CUT_HOLD_OTA);
    CHECK(battery_cut_gate(true, false, false, true) == BATTERY_CUT_HOLD_EPD);
    /* every hold wins over GO, in this order: not due, USB, OTA, e-paper */
    CHECK(battery_cut_gate(true, true, true, true) == BATTERY_CUT_HOLD_USB);
    CHECK(battery_cut_gate(true, false, true, true) == BATTERY_CUT_HOLD_OTA);
    CHECK(battery_cut_gate(false, true, true, true) == BATTERY_CUT_HOLD_NOT_DUE);
    /* GO only from the one combination with nothing in the way */
    int go = 0;
    for (int m = 0; m < 16; m++)
        if (battery_cut_gate(m & 1, m & 2, m & 4, m & 8) == BATTERY_CUT_GO)
            go++;
    CHECK(go == 1);
}

static void test_end_action(void)
{
    CHECK(battery_logic_end_action(true, false) == BATTERY_END_CUT);
    CHECK(battery_logic_end_action(false, false) == BATTERY_END_DEEP_SLEEP);    /* study board: no GPIO42 */
    CHECK(battery_logic_end_action(true, true) == BATTERY_END_DEEP_SLEEP);      /* the cut did not take the board down */
    CHECK(battery_logic_end_action(false, true) == BATTERY_END_DEEP_SLEEP);
}

int main(void)
{
    test_table();
    test_median();
    test_cfg();
    test_isolated_reading_never_triggers();
    test_each_tier_on_its_own();
    test_hysteresis();
    test_spacing();
    test_usb();
    test_implausible();
    test_median_reported();
    test_noisy_discharge();
    test_panel();
    test_ota_and_down();
    test_eco_delay();
    test_boot();
    test_cut_cfg();
    test_cut_needs_n_spaced_readings();
    test_cut_spacing();
    test_cut_resets();
    test_cut_screen_first();
    test_cut_full_discharge();
    test_cut_gate();
    test_end_action();

    printf("battery_logic: %d checks, %d failure(s)\n", s_checks, s_failures);
    return s_failures == 0 ? 0 : 1;
}
