#ifndef SIDE_BAR_MODEL_H
#define SIDE_BAR_MODEL_H

/*
 * Pure logic of the side bar (design/SPEC.md 4): geometry, which screens the navigation offers, what a tap does.
 * No ESP-IDF call and no LVGL: gcc on the host tests it (components/widgets/tests/host/run-side-bar.sh). The drawing
 * is widget/side_bar.c, which only applies what this file decides.
 *
 * All coordinates are relative to the bar, whose top-left corner is (SIDE_BAR_X, SIDE_BAR_Y) on the screen. The SPEC
 * gives them on the screen: x - 720 here, y unchanged.
 */

#include <stdbool.h>
#include <stdint.h>
#include "time_format.h"
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The bar is locked on the right edge of the screen: 80 x 480 at x = 720 (template side_bar.json, SPEC 8.10). */
#define SIDE_BAR_X              720
#define SIDE_BAR_Y              0
#define SIDE_BAR_WIDTH              80
#define SIDE_BAR_HEIGHT              480
#define SIDE_BAR_RULE_W         2       /* the 2 px rule on the left edge, over the whole height (sb_rule) */

/* Centre of the useful column (x 722 to 800): 761 on the screen. */
#define SIDE_BAR_CENTER_X       41

/* The three zones, which can be refreshed alone (SPEC 4.1): multiples of 8 in y. */
#define SIDE_BAR_STATUS_Y       0
#define SIDE_BAR_STATUS_H       96
#define SIDE_BAR_NAV_Y          96
#define SIDE_BAR_NAV_H          288
#define SIDE_BAR_LAST_Y         384
#define SIDE_BAR_LAST_H         96

/* Navigation (SPEC 4.2): n <= 3 boxes of 48 x 48, every 56 px, centred on y = 241; an arrow 43 px beyond the first
 * and the last box. */
#define SIDE_BAR_MAX_SCREENS    3
#define SIDE_BAR_BOX            48
#define SIDE_BAR_BOX_PITCH      56
#define SIDE_BAR_BOX_MID_Y      241
#define SIDE_BAR_ARROW_GAP      43
#define SIDE_BAR_BOX_BORDER     2       /* the frame of the current box */

/* Touch zones (SPEC 4.5), 80 wide: 56 high for a box, 48 high for an arrow. */
#define SIDE_BAR_TAP_CASE_H     56
#define SIDE_BAR_TAP_ARROW_H    48

typedef struct {
    int16_t x, y, w, h;
} side_bar_rect_t;

/* What the navigation looks like for n screens. show is false for n < 2: no arrows, no boxes (SPEC 4.2, one screen). */
typedef struct {
    int             n;                              /* boxes drawn: 0 when show is false */
    bool            show;
    int16_t         up_cy, down_cy;                 /* centre y of the arrows */
    int16_t         box_cy[SIDE_BAR_MAX_SCREENS];   /* centre y of each box */
    side_bar_rect_t tap_up, tap_down;
    side_bar_rect_t tap_case[SIDE_BAR_MAX_SCREENS];
} side_bar_nav_t;

/* Geometry for n screens (n above SIDE_BAR_MAX_SCREENS is cut to it). */
void side_bar_nav_layout(int n, side_bar_nav_t *out);

/* The screens the navigation offers: the indices of the screens that have widgets, in order, at most `max`
 * (SPEC 4.6: MAX_SCREEN is a maximum, not the number of screens that are configured). `configured` has `count`
 * entries. Returns how many were written to `screens`. */
int side_bar_nav_collect(const bool *configured, int count, uint8_t *screens, int max);

/* Position of `screen` among the n screens of the list, or -1 when it is not in it. */
int side_bar_nav_rank(const uint8_t *screens, int n, int screen);

/* A tap: a box (0 to SIDE_BAR_MAX_SCREENS - 1), or an arrow. */
#define SIDE_BAR_TAP_PREV       (-1)
#define SIDE_BAR_TAP_NEXT       (-2)

/* The screen a tap leads to, or -1 when nothing is to be done: fewer than two screens, a box that does not exist,
 * or the screen that is already shown. The arrows go round (the last screen is followed by the first). */
int side_bar_tap_target(const uint8_t *screens, int n, int current_screen, int tap);

/* Left edge of a glyph of `ink_w` pixels whose ink is centred on `centre`: the design puts a digit so (centre minus
 * half of the ink, rounded down), which is not where LVGL puts it when it centres the advance. */
int side_bar_ink_left(int centre, int ink_w);

/* ───────────────────────── STATUS: the battery (SPEC 4.2, 4.3) ───────────────────────── */

/* Glyph and text side by side, centred together on x = 41 (761 on the screen). The glyph box is 24 wide, the text box
 * follows 3 px after it (the 4 px of the SPEC are between the inks). */
#define SIDE_BAR_BAT_ICON_W     24
#define SIDE_BAR_BAT_GAP        3
#define SIDE_BAR_BAT_ICON_Y     10
#define SIDE_BAR_BAT_TEXT_Y     12

/* Below SIDE_BAR_BAT_LOW % the cell is inverted: a black rectangle of 64 x 28 at (9, 8), glyph and text in white.
 * The thresholds are the ones the SPEC proposes (to be set with the protection stop, in volts). */
#define SIDE_BAR_BAT_FULL       70      /* >= : battery-full  U+F240 */
#define SIDE_BAR_BAT_HALF       35      /* >= : battery-half  U+F242 */
#define SIDE_BAR_BAT_LOW        15      /* >= : battery-quarter U+F243, below: battery-empty U+F244 and inverted */
#define SIDE_BAR_BAT_CELL_X     9
#define SIDE_BAR_BAT_CELL_Y     8
#define SIDE_BAR_BAT_CELL_W     64
#define SIDE_BAR_BAT_CELL_H     28

#define SIDE_BAR_GLYPH_BAT_FULL     0xF240u
#define SIDE_BAR_GLYPH_BAT_HALF     0xF242u
#define SIDE_BAR_GLYPH_BAT_QUARTER  0xF243u
#define SIDE_BAR_GLYPH_BAT_EMPTY    0xF244u

typedef struct {
    bool        known;          /* false: no reading (the provider is missing or in error): "--%", never a made-up value */
    int         pct;            /* the rounded percentage, 0 to 100; -1 when unknown */
    uint32_t    glyph;          /* code point of the glyph in symbol_nerdfont_24 */
    bool        inverted;       /* white on a black cell: below SIDE_BAR_BAT_LOW % */
    char        text[8];        /* "86%", "100%", "--%" */
} side_bar_battery_t;

/* What the STATUS zone shows for a reading. The glyph and the inversion follow the rounded value, so that what is
 * written is what decides: 69.6 reads "70%" and shows the full battery. A value outside 0 to 100 is brought back to
 * it; NaN is "no reading". Without a reading the glyph is the empty one, not inverted (the same rule as the
 * battery_display widget): an unknown level is not an alarm. */
void side_bar_battery_state(bool known, float pct, side_bar_battery_t *out);

/* x (in the bar) of the glyph box and of the text box for a text `text_w` px wide: the group of both, with the gap
 * between them, is centred on x = 41.5, rounded down (733 and 760 for "86%", 728 and 755 for "100%" on the screen). */
void side_bar_battery_layout(int text_w, int *icon_x, int *text_x);

/* UTF-8 of a code point (the icon fonts are addressed by it): writes at most 5 bytes with the final 0, returns the
 * length, 0 for a value that is not a character. */
int side_bar_utf8(uint32_t code_point, char out[5]);

/* ───────────────────────── STATUS: the alert box (SPEC 4.2) ───────────────────────── */

/* A box of 28 x 28 under the battery, centred on (41, 66), symbol_nerdfont_28; empty in normal operation. One icon at
 * a time, and the alert wins over the gear. */
#define SIDE_BAR_ALERT_X        27
#define SIDE_BAR_ALERT_Y        52
#define SIDE_BAR_GLYPH_GEAR         0xF013u     /* config mode: the board is awake and reachable by the app */
#define SIDE_BAR_GLYPH_WIFI_ALERT   0xF16B5u    /* the last synchronisation failed */

typedef enum {
    SIDE_BAR_ALERT_NONE = 0,
    SIDE_BAR_ALERT_GEAR,
    SIDE_BAR_ALERT_WIFI
} side_bar_alert_t;

/* Which icon the box shows: the Wi-Fi alert when the last synchronisation failed (even in config mode), else the gear
 * in config mode, else nothing. */
side_bar_alert_t side_bar_alert_choose(bool config_mode, bool sync_failed);

/* Code point of the icon of an alert, 0 for none. */
uint32_t side_bar_alert_glyph(side_bar_alert_t alert);

/* ───────────────────────── LAST: the last refresh (SPEC 4.2, 4.3) ───────────────────────── */

/* Refresh icon (16 px) and "HH:MM" (Regular 16) side by side, centred together on x = 41.5; the date "J MOIS"
 * (Regular 14) under them, centred on x = 41. Positions are the tops of the label boxes, in the bar. */
#define SIDE_BAR_LAST_ICON_W    16
#define SIDE_BAR_LAST_GAP       5
#define SIDE_BAR_LAST_ICON_Y    427
#define SIDE_BAR_LAST_TIME_Y    425
#define SIDE_BAR_LAST_DATE_Y    450
#define SIDE_BAR_GLYPH_REFRESH  0xF0450u

typedef struct {
    bool        valid;          /* false: no real time (the Wi-Fi was never joined since power-up) */
    char        time[8];        /* "14:32", 12 h "2:32p" (compact: the bar is 80 px wide), "--:--" */
    char        date[12];       /* "9 NOV", "10 NOV", "--" */
} side_bar_last_t;

/* What the LAST zone shows. `local` is the time of the refresh in the local time, NULL or `synced` false when there
 * is no real time: "--:--" and "--", never a made-up time. Time in 24 h ("14:32") or, in 12 h, in the compact form of
 * time_format.h ("2:32p"): icon, "12:32 PM" and the gaps are 89 px, the bar is 80, "12:32p" with the icon is 71. Day
 * without a leading zero, English month in capitals (a table, so that the language of the C library does not matter). */
void side_bar_last_state(bool synced, const struct tm *local, time_format_t fmt, side_bar_last_t *out);

/* x (in the bar) of the icon, of the time and of the date for a time `time_w` px wide and a date `date_w` px wide:
 * icon and time are centred together (731 and 752 for "14:32" on the screen), the date alone (740 for "9 NOV", 736
 * for "10 NOV"). */
void side_bar_last_layout(int time_w, int date_w, int *icon_x, int *time_x, int *date_x);

#ifdef __cplusplus
}
#endif

#endif
