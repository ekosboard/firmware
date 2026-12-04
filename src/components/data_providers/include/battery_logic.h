#ifndef BATTERY_LOGIC_H
#define BATTERY_LOGIC_H

/* Pure battery logic: no ESP-IDF call, no global state, so that gcc on the host can test it
 * (components/data_providers/tests/host/). The hardware side (ADC, PGOOD, NVS, tasks) is
 * battery_adc.c and battery_monitor.c, which only feed these functions.
 *
 * What it decides, in volts-as-millivolts, from readings taken AT REST (right after a wake-up,
 * before the Wi-Fi and the e-paper draw current):
 *   - the charge left (battery_logic_mv_to_pct), from the discharge of this cell;
 *   - the tier (normal, eco, low, empty): a tier is entered only when the last N readings, each
 *     from another wake-up, are all below its threshold, and left when N readings are all above
 *     the threshold plus a hysteresis. A single reading never changes a tier;
 *   - what the panel has to show (the low / empty screens once, then the widgets again);
 *   - whether an OTA update is allowed, and the boot decision of a cell that is empty. */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Largest median window (battery_cfg_t.window). */
#define BATTERY_WINDOW_MAX      9

typedef enum {
    BATTERY_TIER_NORMAL = 0,    /* above the eco threshold, or USB present */
    BATTERY_TIER_ECO,           /* longer update intervals */
    BATTERY_TIER_LOW,           /* "battery low" screen once, no OTA */
    BATTERY_TIER_EMPTY,         /* "battery empty" screen, the board lies down without Wi-Fi */
} battery_tier_t;

typedef struct {
    int      eco_mv;            /* eco_mv > low_mv > empty_mv */
    int      low_mv;
    int      empty_mv;
    int      hyst_mv;           /* a tier is left above its threshold + hyst_mv */
    int      confirm_n;         /* N: readings (from N wake-ups) that must agree to change a tier */
    int      window;            /* readings of the median that is reported (<= BATTERY_WINDOW_MAX) */
    uint32_t spacing_s;         /* two readings closer than this count as the same wake-up */
    int      valid_min_mv;      /* outside [valid_min_mv, valid_max_mv] there is no cell on the sense line */
    int      valid_max_mv;
} battery_cfg_t;

/* ------------------------------------------------------------------------- readings */

/* Charge left in percent (0.0 to 100.0) for a cell voltage at rest, by interpolation in the discharge
 * table of the cell of the board (data/discharge of 2026-11-30, 135 mA). Below the table: 0. Never
 * floored at 3.0 V: the table goes down to 2.9 V. */
float battery_logic_mv_to_pct(int mv);

/* Median of n values (n >= 1; for an even n, the mean of the two middle ones). 0 for n < 1. */
int battery_logic_median(const int *v, int n);

/* Mean of the n values left once the `trim` lowest and the `trim` highest are dropped (the array is
 * sorted in place). Falls back to the median when 2 * trim >= n. */
int battery_logic_trimmed_mean(int *v, int n, int trim);

/* False for a reading that cannot be a cell (no cell, a floating sense line). */
bool battery_logic_mv_plausible(const battery_cfg_t *cfg, int mv);

/* The configuration is usable: ordered thresholds, N and window in range. */
bool battery_logic_cfg_valid(const battery_cfg_t *cfg);

/* Tier of ONE reading, without any memory. down: the deepest tier whose threshold the reading is
 * below. up: the deepest tier whose threshold + hysteresis the reading is still below (a reading that
 * is between the two keeps the tier it has). */
battery_tier_t battery_logic_tier_down(const battery_cfg_t *cfg, int mv);
battery_tier_t battery_logic_tier_up(const battery_cfg_t *cfg, int mv);

/* ------------------------------------------------------------------------- state machine */

typedef struct {
    int             win[BATTERY_WINDOW_MAX];    /* accepted rest readings, a ring */
    int             count;                      /* how many are held (<= cfg.window) */
    int             head;                       /* where the next one goes */
    uint32_t        last_s;                     /* time of the last accepted reading */
    bool            has_last;
    int             last_mv;                    /* last plausible reading, accepted or not */
    bool            has_reading;
    battery_tier_t  tier;
    bool            usb;
} battery_state_t;

typedef struct {
    battery_tier_t  prev_tier;
    battery_tier_t  tier;
    bool            changed;        /* tier != prev_tier */
    bool            accepted;       /* the reading counted as a new wake-up */
    bool            usb_changed;
    int             median_mv;      /* median of the held readings (0 when none) */
    bool            has_median;
} battery_update_t;

void battery_state_init(battery_state_t *s);

/* One rest reading, once per wake-up.
 *  usb:   PGOOD says USB is plugged. No decision is taken: the readings held are dropped (a cell on the
 *         charger is not at rest), the tier goes back to NORMAL, the reading is not kept.
 *  mv:    the reading, offset already applied, NOT floored. An implausible one is ignored.
 *  now_s: seconds, any origin, must not run backwards. */
battery_update_t battery_state_feed(battery_state_t *s, const battery_cfg_t *cfg,
                                    uint32_t now_s, int mv, bool usb);

/* The tier the rest of the firmware acts on: NORMAL while USB is plugged. */
battery_tier_t battery_state_effective_tier(const battery_state_t *s);

/* ------------------------------------------------------------------------- panel */

/* What one of our screens is on the e-paper. */
typedef enum {
    BATTERY_PANEL_NONE = 0,     /* the widgets (or a system screen that is not ours) */
    BATTERY_PANEL_LOW,
    BATTERY_PANEL_EMPTY,
} battery_panel_t;

typedef enum {
    BATTERY_PANEL_ACT_NONE = 0,
    BATTERY_PANEL_ACT_SHOW_LOW,
    BATTERY_PANEL_ACT_SHOW_EMPTY,
    BATTERY_PANEL_ACT_RESTORE,  /* the widget screen has to come back */
} battery_panel_act_t;

/* What the panel has to show for this tier (empty with USB plugged shows nothing of ours), compared
 * with what it shows. A screen is asked for once: the same tier at the next wake-up asks nothing. */
battery_panel_t     battery_logic_panel_wanted(battery_tier_t tier, bool usb);
battery_panel_act_t battery_logic_panel_action(battery_panel_t shown, battery_panel_t wanted);

/* ------------------------------------------------------------------------- uses of the tier */

/* An OTA update may start: USB plugged, or the tier is better than LOW. */
bool battery_logic_ok_for_ota(battery_tier_t tier, bool usb);

/* The board lies down without Wi-Fi: EMPTY and no USB. */
bool battery_logic_stay_down(battery_tier_t tier, bool usb);

/* Stretches a delay of the update manager in eco and low: delay * factor, at most max_extra_ms more.
 * A delay that means "never" (>= never_ms) and a factor of 1 are left as they are. */
uint32_t battery_logic_eco_delay(battery_tier_t tier, uint32_t delay_ms, int factor,
                                 uint32_t max_extra_ms, uint32_t never_ms);

/* ------------------------------------------------------------------------- boot */

typedef enum {
    BATTERY_BOOT_GO = 0,        /* start as usual */
    BATTERY_BOOT_STAY_DOWN,     /* cell empty, USB absent: no Wi-Fi, lie down */
} battery_boot_t;

/* Decision at the start, from n readings taken one after the other (there is no history at a start):
 * stay down only when USB is absent, every reading is plausible and every one is below the empty
 * threshold, plus the hysteresis when the board had been put down for an empty cell before
 * (empty_latched), so that the rebound of a cell that rests after a brown-out does not let the Wi-Fi
 * start again. */
battery_boot_t battery_logic_boot_decide(const battery_cfg_t *cfg, const int *mv, int n,
                                         bool usb, bool empty_latched);

/* ------------------------------------------------------------------------- the cut (P3) */

/* The last step of the empty tier: the power is cut (GPIO42, battery_cut in main) once the board has said
 * "empty" on the e-paper and the cell has stayed below the cut threshold for confirm_n readings, each from
 * another wake-up (spacing_s apart), with no USB. A reading above the threshold, USB, a doubtful reading or a
 * tier that is no longer empty starts the count again. The cut is never a first reaction: the screen comes
 * first and is held, the cut needs confirm_n more wake-ups (15 minutes with the defaults), time to plug USB. */
typedef struct {
    int      cut_mv;            /* every counted reading is below this; <= empty_mv */
    int      confirm_n;         /* readings, from as many wake-ups, that must agree */
    uint32_t spacing_s;         /* two readings closer than this count as one */
} battery_cut_cfg_t;

typedef struct {
    int      count;             /* consecutive qualifying readings, at most confirm_n */
    uint32_t last_s;            /* time of the last counted reading */
    bool     has_last;
} battery_cut_state_t;

typedef struct {
    uint32_t        now_s;              /* seconds, any origin, must not run backwards */
    int             mv;                 /* the rest reading of this wake-up */
    bool            plausible;          /* a reading was taken and it can be a cell */
    bool            usb;
    battery_tier_t  tier;               /* the tier now (before the USB rule: usb is its own input) */
    bool            empty_screen_shown; /* the "battery empty" screen is on the e-paper */
} battery_cut_obs_t;

void battery_cut_init(battery_cut_state_t *s);
void battery_cut_reset(battery_cut_state_t *s);

/* confirm_n in 1..BATTERY_WINDOW_MAX, valid_min <= cut_mv <= the empty threshold of tiers. */
bool battery_cut_cfg_valid(const battery_cut_cfg_t *cut, const battery_cfg_t *tiers);

/* One rest reading per wake-up. True when the cut is due (and stays true while the conditions hold). */
bool battery_cut_feed(battery_cut_state_t *s, const battery_cut_cfg_t *cfg, const battery_cut_obs_t *obs);

/* What decides at the very moment of the cut, after the count says "due": what is read again and what runs
 * now. Anything but GO leaves the count as it is: the next wake-up tries again. */
typedef enum {
    BATTERY_CUT_GO = 0,
    BATTERY_CUT_HOLD_NOT_DUE,
    BATTERY_CUT_HOLD_USB,       /* USB read again: plugged */
    BATTERY_CUT_HOLD_OTA,       /* an OTA session is open */
    BATTERY_CUT_HOLD_EPD,       /* the e-paper is refreshing */
} battery_cut_gate_t;

battery_cut_gate_t battery_cut_gate(bool due, bool usb_now, bool ota_busy, bool epd_busy);

/* How the empty tier ends: cut the power, or (no GPIO42 on the board, or a cut that did not take the board
 * down) a long deep sleep that PGOOD and a timer end. */
typedef enum {
    BATTERY_END_CUT = 0,
    BATTERY_END_DEEP_SLEEP,
} battery_end_t;

battery_end_t battery_logic_end_action(bool cut_wired, bool cut_failed);

#ifdef __cplusplus
}
#endif

#endif /* BATTERY_LOGIC_H */
