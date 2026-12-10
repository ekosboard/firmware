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

#ifdef __cplusplus
}
#endif

#endif
