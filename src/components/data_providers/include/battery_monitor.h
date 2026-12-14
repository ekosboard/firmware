#ifndef BATTERY_MONITOR_H
#define BATTERY_MONITOR_H

/* The battery as the rest of the firmware sees it: readings at rest, USB (PGOOD), tiers.
 *
 * The decisions are battery_logic.h (pure, tested on the host); this file is the hardware and the state around
 * them: the ADC (battery_adc.c), the PGOOD pin of the BQ24075 (GPIO9, open drain, active low, internal pull-up),
 * one marker in NVS, a mutex. Thresholds and counts are Kconfig options (EKOS -- Data Providers ->
 * Battery management). Who acts on the tier:
 *   - power_manager_task: battery_monitor_wake() right after every wake-up, before the e-paper and the Wi-Fi
 *     draw current; then the screens (battery_policy.c in main);
 *   - state_init_handler: battery_monitor_boot() at the start (a board that boots on an empty cell lies down
 *     again instead of starting the Wi-Fi);
 *   - update_manager_task: battery_eco_stretch_ms() (longer intervals in eco and low);
 *   - the OTA start route: battery_ok_for_ota() (shared with fw#31).
 * The power cut (phase P3 of PLAN-BATTERIE-GPIO42.md) is decided here (battery_cut_feed: count of rest readings) and
 * done in main/battery_cut.c with the primitives at the end of this file (marker in NVS, GPIO42). */

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "sdkconfig.h"
#include "battery_logic.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What is known now, for the provider (battery_pct, battery_voltage, battery_mv, battery_usb). */
typedef struct {
    int             mv;         /* median of the rest readings; the reading of the moment on USB or before any */
    float           pct;        /* battery_logic_mv_to_pct(mv) */
    bool            usb;        /* PGOOD, read now */
    bool            from_rest;  /* mv is the median of rest readings (not a live reading) */
    battery_tier_t  tier;       /* NORMAL while USB is plugged */
} battery_status_t;

/* What one wake-up learned (battery_monitor_wake). */
typedef struct {
    bool                valid;      /* a reading was taken (ADC working) */
    int                 mv;         /* the reading of this wake-up, offset applied, not floored */
    int                 median_mv;  /* median of the rest readings held, 0 if none */
    float               pct;        /* of the median (or of the reading when there is no median) */
    bool                usb;
    battery_tier_t      tier;       /* effective: NORMAL while USB is plugged */
    battery_tier_t      prev_tier;
    bool                changed;
    battery_panel_act_t panel_act;  /* what the e-paper has to show: asked once per episode */
    bool                stay_down;  /* EMPTY and no USB: no Wi-Fi, no cycle, lie down again */
    bool                cut_due;    /* the empty screen is up and the cell stayed under the cut threshold N times */
} battery_wake_t;

/* What the start learned (battery_monitor_boot). */
typedef struct {
    bool    stay_down;      /* cell empty, no USB: do not start the Wi-Fi */
    bool    usb;
    int     mv;             /* median of the boot readings */
    bool    panel_is_empty; /* the "empty" screen is already on the e-paper (marker in NVS) */
    bool    cut_due;        /* same as battery_wake_t.cut_due, counted from the readings of the starts */
} battery_boot_info_t;

#ifdef CONFIG_PROVIDER_BATTERY

/* Called by the provider init (provider_manager_init), once the ADC works: PGOOD pin, state, marker. */
esp_err_t   battery_monitor_init(void);

/* One reading at rest, to be called ONCE per wake-up, first thing, before anything draws current. Feeds the
 * state machine (one reading per wake-up; two within SAMPLE_SPACING count as one). */
battery_wake_t battery_monitor_wake(void);

/* At the start, before the Wi-Fi and the e-paper: BATTERY_CONFIRM_N readings one after the other (there is no
 * history yet), then the decision. Seeds the state machine. */
battery_boot_info_t battery_monitor_boot(void);

/* The caller drew a screen of ours (or put the widgets back): the monitor stops asking for it. Also keeps the
 * NVS marker "the empty screen is on the e-paper" (what makes a restart on an empty cell cheap). */
void        battery_monitor_panel_shown(battery_panel_t panel);

/* For the provider: the median at rest, or a live reading when USB is plugged or nothing was read yet. */
esp_err_t   battery_monitor_get(battery_status_t *out);

/* The tier now (NORMAL while USB is plugged). */
battery_tier_t battery_monitor_tier(void);

/* An OTA update may start: USB plugged (PGOOD read now), or the tier is better than LOW. Always true when the
 * battery provider is not compiled or not working (no information is not a refusal). Shared with fw#31. */
bool        battery_ok_for_ota(void);

/* delay_ms stretched in eco and low (BATTERY_ECO_FACTOR, at most BATTERY_ECO_MAX_EXTRA_MIN more); the
 * "never" delay (>= TIMER_MASK) is returned as it is. */
uint32_t    battery_eco_stretch_ms(uint32_t delay_ms);

/* The sleep of the board while it lies down on an empty cell (BATTERY_EMPTY_SLEEP_MIN). */
uint32_t    battery_empty_sleep_ms(void);

const char *battery_tier_str(battery_tier_t tier);

/* --- primitives of the power cut (main/battery_cut.c is the only caller) --- */

/* PGOOD read now (not the one of the last wake-up). */
bool        battery_monitor_usb_now(void);

/* The previous power-off was a cut for an empty cell (the NVS marker was set at this start; the monitor cleared
 * it after reading it). Also logged at the start. */
bool        battery_monitor_booted_after_cut(void);

/* Writes (on) or clears (off) the NVS marker "cut for empty battery" and reads it back. True only when what is
 * stored is what was asked: the cut is not done otherwise. */
bool        battery_monitor_cut_marker(bool on);

/* GPIO42 high: the latch cuts the cell off. Returns when the pin is driven (the board is gone a few ms later when
 * it works). battery_monitor_cut_release() drives it low again (a cut that did not take effect). */
esp_err_t   battery_monitor_cut_pull(void);
void        battery_monitor_cut_release(void);

#else /* provider not compiled: the battery is not watched, nothing is refused or stretched */

static inline esp_err_t battery_monitor_init(void)              { return ESP_ERR_NOT_SUPPORTED; }
static inline battery_wake_t battery_monitor_wake(void)         { battery_wake_t w = {0}; return w; }
static inline battery_boot_info_t battery_monitor_boot(void)    { battery_boot_info_t b = {0}; return b; }
static inline void battery_monitor_panel_shown(battery_panel_t p) { (void)p; }
static inline esp_err_t battery_monitor_get(battery_status_t *o) { (void)o; return ESP_ERR_NOT_SUPPORTED; }
static inline battery_tier_t battery_monitor_tier(void)         { return BATTERY_TIER_NORMAL; }
static inline bool battery_ok_for_ota(void)                     { return true; }
static inline uint32_t battery_eco_stretch_ms(uint32_t d)       { return d; }
static inline uint32_t battery_empty_sleep_ms(void)             { return 5u * 60u * 1000u; }
static inline const char *battery_tier_str(battery_tier_t t)    { (void)t; return "normal"; }
static inline bool battery_monitor_usb_now(void)                { return false; }
static inline bool battery_monitor_booted_after_cut(void)       { return false; }
static inline bool battery_monitor_cut_marker(bool on)          { (void)on; return false; }
static inline esp_err_t battery_monitor_cut_pull(void)          { return ESP_ERR_NOT_SUPPORTED; }
static inline void battery_monitor_cut_release(void)            { }

#endif

#ifdef __cplusplus
}
#endif

#endif /* BATTERY_MONITOR_H */
