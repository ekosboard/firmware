#include "battery_logic.h"

#include <stddef.h>
#include <string.h>

/* No ESP-IDF include here: this file is compiled by gcc on the host too (tests/host/). */

/* ------------------------------------------------------------------------------------------------
 * Charge left, by interpolation, for the cell of the board.
 *
 * Source: the discharge of 2026-11-30 to 2026-12-02 (~/ekos-recovery/discharge/2026-11-30.csv,
 * DECHARGE-RESULTATS-2026-12-02.md section 3): Wi-Fi on, about 135 mA, from 4.09 V to the end of the cell.
 * Each point is the share of the logged discharge time that was still to come the first time the cell
 * read that voltage (every 60 mV, the resolution of the log being 12 mV). So "charge left" here is a
 * share of THAT discharge, which starts at 4.09 V: above 4.10 V it stays at 100.
 *
 * What it does not say:
 *  - between 3.97 V and 3.99 V the cell stayed about 5 hours: the charge left there is anywhere between 77 and
 *    98 percent, the table draws the straight line between the two ends;
 *  - the table is read under load, the firmware reads at rest, a few tens of millivolts higher (not measured
 *    yet: DECHARGE-RESULTATS section 5.3);
 *  - the 12 mV steps and the ADC itself were never compared with a meter (section 5.2).
 * The tiers do not use it: they work on millivolts. It only feeds the percentage that people read.
 * ---------------------------------------------------------------------------------------------- */
typedef struct { int mv; float pct; } table_point_t;

static const table_point_t k_table[] = {
    { 4200, 100.0f },
    { 4100, 100.0f },
    { 4020,  99.5f },
    { 3960,  76.5f },
    { 3900,  70.3f },
    { 3840,  66.2f },
    { 3780,  40.7f },
    { 3720,  29.7f },
    { 3660,  25.0f },
    { 3600,  20.8f },
    { 3540,  17.4f },
    { 3480,  13.0f },
    { 3420,   8.0f },
    { 3360,   6.1f },
    { 3300,   5.1f },
    { 3240,   4.0f },
    { 3180,   3.1f },
    { 3120,   2.4f },
    { 3060,   1.9f },
    { 3000,   1.3f },
    { 2900,   0.0f },
};
#define TABLE_LEN   (sizeof(k_table) / sizeof(k_table[0]))

float battery_logic_mv_to_pct(int mv)
{
    if (mv >= k_table[0].mv)
        return k_table[0].pct;
    if (mv <= k_table[TABLE_LEN - 1].mv)
        return k_table[TABLE_LEN - 1].pct;

    for (size_t i = 1; i < TABLE_LEN; i++)
    {
        if (mv >= k_table[i].mv)
        {
            const table_point_t *hi = &k_table[i - 1];
            const table_point_t *lo = &k_table[i];
            float t = (float)(mv - lo->mv) / (float)(hi->mv - lo->mv);
            return lo->pct + t * (hi->pct - lo->pct);
        }
    }
    return 0.0f;
}

/* ------------------------------------------------------------------------------------------------ */

#define SORT_MAX    32

static void sort_ints(int *v, int n)
{
    for (int i = 1; i < n; i++)
    {
        int x = v[i];
        int j = i - 1;
        while (j >= 0 && v[j] > x)
        {
            v[j + 1] = v[j];
            j--;
        }
        v[j + 1] = x;
    }
}

int battery_logic_median(const int *v, int n)
{
    if (v == NULL || n < 1)
        return 0;
    if (n > SORT_MAX)
        n = SORT_MAX;

    int tmp[SORT_MAX];
    memcpy(tmp, v, (size_t)n * sizeof(int));
    sort_ints(tmp, n);

    if (n % 2 == 1)
        return tmp[n / 2];
    return (tmp[n / 2 - 1] + tmp[n / 2]) / 2;
}

int battery_logic_trimmed_mean(int *v, int n, int trim)
{
    if (v == NULL || n < 1)
        return 0;

    sort_ints(v, n);

    if (trim < 0 || 2 * trim >= n)
        return (n % 2 == 1) ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;

    long sum = 0;
    for (int i = trim; i < n - trim; i++)
        sum += v[i];
    int kept = n - 2 * trim;
    return (int)((sum + kept / 2) / kept);
}

bool battery_logic_mv_plausible(const battery_cfg_t *cfg, int mv)
{
    return mv >= cfg->valid_min_mv && mv <= cfg->valid_max_mv;
}

bool battery_logic_cfg_valid(const battery_cfg_t *cfg)
{
    if (cfg == NULL)
        return false;
    if (!(cfg->eco_mv > cfg->low_mv && cfg->low_mv > cfg->empty_mv))
        return false;
    if (cfg->hyst_mv < 0)
        return false;
    if (cfg->window < 1 || cfg->window > BATTERY_WINDOW_MAX)
        return false;
    if (cfg->confirm_n < 1 || cfg->confirm_n > cfg->window)
        return false;
    if (cfg->valid_min_mv >= cfg->valid_max_mv)
        return false;
    return true;
}

battery_tier_t battery_logic_tier_down(const battery_cfg_t *cfg, int mv)
{
    if (mv < cfg->empty_mv) return BATTERY_TIER_EMPTY;
    if (mv < cfg->low_mv)   return BATTERY_TIER_LOW;
    if (mv < cfg->eco_mv)   return BATTERY_TIER_ECO;
    return BATTERY_TIER_NORMAL;
}

battery_tier_t battery_logic_tier_up(const battery_cfg_t *cfg, int mv)
{
    if (mv < cfg->empty_mv + cfg->hyst_mv) return BATTERY_TIER_EMPTY;
    if (mv < cfg->low_mv + cfg->hyst_mv)   return BATTERY_TIER_LOW;
    if (mv < cfg->eco_mv + cfg->hyst_mv)   return BATTERY_TIER_ECO;
    return BATTERY_TIER_NORMAL;
}

/* ------------------------------------------------------------------------------------------------ */

void battery_state_init(battery_state_t *s)
{
    memset(s, 0, sizeof(*s));
    s->tier = BATTERY_TIER_NORMAL;
}

static int ring_index(const battery_state_t *s, const battery_cfg_t *cfg, int back)
{
    /* back = 0: the newest reading */
    int i = s->head - 1 - back;
    while (i < 0)
        i += cfg->window;
    return i % cfg->window;
}

static int held_median(const battery_state_t *s, const battery_cfg_t *cfg)
{
    int tmp[BATTERY_WINDOW_MAX];
    for (int k = 0; k < s->count; k++)
        tmp[k] = s->win[ring_index(s, cfg, k)];
    return battery_logic_median(tmp, s->count);
}

battery_update_t battery_state_feed(battery_state_t *s, const battery_cfg_t *cfg,
                                    uint32_t now_s, int mv, bool usb)
{
    battery_update_t r;
    memset(&r, 0, sizeof(r));
    r.prev_tier = s->tier;
    r.tier = s->tier;

    if (usb)
    {
        r.usb_changed = !s->usb;
        s->usb = true;
        /* A cell on the charger is not at rest: nothing read now says what is left, and what was read
         * before says nothing about what the charger has done since. Start again when it is unplugged. */
        s->count = 0;
        s->head = 0;
        s->has_last = false;
        s->tier = BATTERY_TIER_NORMAL;
        r.tier = BATTERY_TIER_NORMAL;
        r.changed = (r.prev_tier != BATTERY_TIER_NORMAL);
        return r;
    }

    r.usb_changed = s->usb;
    s->usb = false;

    if (!battery_logic_mv_plausible(cfg, mv))
    {
        /* No cell on the sense line (or a floating one): not a reading, the tier stays where it is. */
        r.has_median = s->count > 0;
        r.median_mv = r.has_median ? held_median(s, cfg) : 0;
        return r;
    }

    s->last_mv = mv;
    s->has_reading = true;

    if (s->has_last && now_s >= s->last_s && (now_s - s->last_s) < cfg->spacing_s)
    {
        /* The same wake-up (a press right after a timer wake): not a new reading. */
        r.has_median = s->count > 0;
        r.median_mv = r.has_median ? held_median(s, cfg) : 0;
        return r;
    }

    s->win[s->head] = mv;
    s->head = (s->head + 1) % cfg->window;
    if (s->count < cfg->window)
        s->count++;
    s->last_s = now_s;
    s->has_last = true;
    r.accepted = true;

    if (s->count >= cfg->confirm_n)
    {
        /* The N newest readings must ALL agree: the lowest tier they all reach going down, the highest tier
         * they all still hold going up. The first can only deepen the tier, the second only lighten it. */
        battery_tier_t down = BATTERY_TIER_EMPTY;
        battery_tier_t up = BATTERY_TIER_NORMAL;
        for (int k = 0; k < cfg->confirm_n; k++)
        {
            int v = s->win[ring_index(s, cfg, k)];
            battery_tier_t d = battery_logic_tier_down(cfg, v);
            battery_tier_t u = battery_logic_tier_up(cfg, v);
            if (d < down) down = d;
            if (u > up)   up = u;
        }
        if (down > s->tier)
            s->tier = down;
        else if (up < s->tier)
            s->tier = up;
    }

    r.tier = s->tier;
    r.changed = (r.tier != r.prev_tier);
    r.has_median = true;
    r.median_mv = held_median(s, cfg);
    return r;
}

battery_tier_t battery_state_effective_tier(const battery_state_t *s)
{
    return s->usb ? BATTERY_TIER_NORMAL : s->tier;
}

/* ------------------------------------------------------------------------------------------------ */

battery_panel_t battery_logic_panel_wanted(battery_tier_t tier, bool usb)
{
    if (usb)
        return BATTERY_PANEL_NONE;
    if (tier == BATTERY_TIER_EMPTY)
        return BATTERY_PANEL_EMPTY;
    if (tier == BATTERY_TIER_LOW)
        return BATTERY_PANEL_LOW;
    return BATTERY_PANEL_NONE;
}

battery_panel_act_t battery_logic_panel_action(battery_panel_t shown, battery_panel_t wanted)
{
    if (shown == wanted)
        return BATTERY_PANEL_ACT_NONE;
    switch (wanted)
    {
        case BATTERY_PANEL_LOW:     return BATTERY_PANEL_ACT_SHOW_LOW;
        case BATTERY_PANEL_EMPTY:   return BATTERY_PANEL_ACT_SHOW_EMPTY;
        default:                    return BATTERY_PANEL_ACT_RESTORE;
    }
}

bool battery_logic_ok_for_ota(battery_tier_t tier, bool usb)
{
    return usb || tier < BATTERY_TIER_LOW;
}

bool battery_logic_stay_down(battery_tier_t tier, bool usb)
{
    return !usb && tier == BATTERY_TIER_EMPTY;
}

uint32_t battery_logic_eco_delay(battery_tier_t tier, uint32_t delay_ms, int factor,
                                 uint32_t max_extra_ms, uint32_t never_ms)
{
    if (tier < BATTERY_TIER_ECO || factor <= 1 || delay_ms >= never_ms)
        return delay_ms;

    uint64_t extra = (uint64_t)delay_ms * (uint64_t)(factor - 1);
    if (extra > max_extra_ms)
        extra = max_extra_ms;

    uint64_t out = (uint64_t)delay_ms + extra;
    if (out >= never_ms)
        out = (uint64_t)never_ms - 1;
    return (uint32_t)out;
}

battery_boot_t battery_logic_boot_decide(const battery_cfg_t *cfg, const int *mv, int n,
                                         bool usb, bool empty_latched)
{
    if (usb || mv == NULL || n < 1)
        return BATTERY_BOOT_GO;

    int thr = cfg->empty_mv + (empty_latched ? cfg->hyst_mv : 0);
    for (int i = 0; i < n; i++)
    {
        if (!battery_logic_mv_plausible(cfg, mv[i]))
            return BATTERY_BOOT_GO;     /* cannot tell: do not keep a board down on a doubtful line */
        if (mv[i] >= thr)
            return BATTERY_BOOT_GO;
    }
    return BATTERY_BOOT_STAY_DOWN;
}

/* ------------------------------------------------------------------------------------------------ the cut */

void battery_cut_reset(battery_cut_state_t *s)
{
    s->count = 0;
    s->last_s = 0;
    s->has_last = false;
}

void battery_cut_init(battery_cut_state_t *s)
{
    battery_cut_reset(s);
}

bool battery_cut_cfg_valid(const battery_cut_cfg_t *cut, const battery_cfg_t *tiers)
{
    if (cut == NULL || tiers == NULL)
        return false;
    if (cut->confirm_n < 1 || cut->confirm_n > BATTERY_WINDOW_MAX)
        return false;
    return cut->cut_mv >= tiers->valid_min_mv && cut->cut_mv <= tiers->empty_mv;
}

bool battery_cut_feed(battery_cut_state_t *s, const battery_cut_cfg_t *cfg, const battery_cut_obs_t *obs)
{
    /* Nothing that is not a clean rest reading of an empty cell with no USB, under the threshold, counts */
    if (obs->usb || !obs->plausible || obs->tier != BATTERY_TIER_EMPTY || !obs->empty_screen_shown ||
        obs->mv >= cfg->cut_mv)
    {
        battery_cut_reset(s);
        return false;
    }

    if (!s->has_last || obs->now_s - s->last_s >= cfg->spacing_s)
    {
        if (s->count < cfg->confirm_n)
            s->count++;
        s->last_s = obs->now_s;
        s->has_last = true;
    }
    return s->count >= cfg->confirm_n;
}

battery_cut_gate_t battery_cut_gate(bool due, bool usb_now, bool ota_busy, bool epd_busy)
{
    if (!due)
        return BATTERY_CUT_HOLD_NOT_DUE;
    if (usb_now)
        return BATTERY_CUT_HOLD_USB;
    if (ota_busy)
        return BATTERY_CUT_HOLD_OTA;
    if (epd_busy)
        return BATTERY_CUT_HOLD_EPD;
    return BATTERY_CUT_GO;
}

battery_end_t battery_logic_end_action(bool cut_wired, bool cut_failed)
{
    return (cut_wired && !cut_failed) ? BATTERY_END_CUT : BATTERY_END_DEEP_SLEEP;
}
