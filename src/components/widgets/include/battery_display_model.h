#ifndef BATTERY_DISPLAY_MODEL_H
#define BATTERY_DISPLAY_MODEL_H

/*
 * Pure logic of the battery_display widget (design SPEC 8.6, rework of 2026-12-20): which of the three layouts a box
 * gets, where each element goes, and what a reading looks like (glyph, texts, inverse video). No ESP-IDF call and no
 * LVGL: gcc on the host tests it (components/widgets/tests/host/run-battery-display.sh). The drawing is
 * widget/battery_display.c, which only applies what this file decides.
 *
 * Every coordinate is relative to the top-left corner of the box. The 4 px frame of the box (widget_frame.h) takes
 * nothing from the content area, so the positions are the ones of the design.
 *
 * The battery glyphs and their thresholds are the ones of the side bar (side_bar_battery_state(): >= 70 full, >= 35
 * half, >= 15 quarter, below that empty and inverted), taken from there, not copied: the two cannot disagree.
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BATTERY_DISPLAY_MINI = 0,   /* 114 x 44: icon and percentage on one row, never a voltage (size.min of the template) */
    BATTERY_DISPLAY_S,          /* 150 x 100 (the default): icon 32 px, percentage Bold 32, voltage Regular 22 under it */
    BATTERY_DISPLAY_M           /* 250 x 140: icon 48 px, percentage Bold 64, a 2 px rule, voltage Regular 24 */
} battery_display_class_t;

/* The class of a box: M from 250 x 140, S from 150 x 100, MINI below (integer comparisons, both directions). */
#define BATTERY_DISPLAY_M_W     250
#define BATTERY_DISPLAY_M_H     140
#define BATTERY_DISPLAY_S_W     150
#define BATTERY_DISPLAY_S_H     100

battery_display_class_t battery_display_class(int w, int h);

/* The template setting `show_voltage` (type boolean, a string like every setting, default "true"): anything but the
 * string "false" shows the voltage, and so does no value at all (an instance that predates the setting). */
bool battery_display_show_voltage(const char *value);

/* ───────────────────────── layout ───────────────────────── */

/* Margins. The text of a row starts at a fixed x: the percentage runs from 8 % to 100 %, centring the row would move
 * the icon from one refresh to the next. */
#define BATTERY_DISPLAY_MARGIN_MINI     10
#define BATTERY_DISPLAY_MARGIN          16      /* S and M, and the right end of the rule of M */

/* Line heights of the fonts the layout is made for (the harness checks them against the fonts of the firmware). */
#define BATTERY_DISPLAY_MINI_PCT_H      28      /* roboto_bold_24 */
#define BATTERY_DISPLAY_S_PCT_H         37      /* roboto_bold_32 */
#define BATTERY_DISPLAY_M_PCT_H         76      /* roboto_bold_64 */

typedef struct {
    battery_display_class_t cls;
    int     icon_px;                /* symbol_nerdfont_<icon_px>: 24, 32 or 48 */
    int     pct_px;                 /* roboto_bold_<pct_px>: 24, 32 or 64 */
    int     icon_x, icon_y;         /* the box of the glyph label */
    int     pct_x, pct_y;           /* the box of the percentage label */
    bool    has_volt;               /* the voltage label is there (S and M, and show_voltage) */
    int     volt_px;                /* roboto_reg_<volt_px>: 22 (S) or 24 (M); 0 without a voltage */
    int     volt_x, volt_y;
    bool    has_rule;               /* the rule of M, with the voltage only */
    int     rule_x, rule_y, rule_w, rule_h;
} battery_display_layout_t;

/* Where everything goes in a box of w x h. `frame` is the width of the frame the box carries (WIDGET_FRAME_WIDTH, 0
 * for a box that has none): with no voltage the row is centred vertically in the box minus the frame. With a voltage
 * everything is anchored to the top-left corner, as in the design. MINI is anchored and ignores both `show_voltage`
 * and the height. */
void battery_display_layout(int w, int h, int frame, bool show_voltage, battery_display_layout_t *out);

/* ───────────────────────── what a reading looks like ───────────────────────── */

typedef enum {
    BATTERY_DISPLAY_READING_OK = 0,     /* the provider answered with a percentage */
    BATTERY_DISPLAY_READING_NONE,       /* no measurement: the provider is missing, or has no percentage */
    BATTERY_DISPLAY_READING_ERROR       /* the provider answered with an error status */
} battery_display_reading_t;

typedef struct {
    uint32_t    glyph;          /* code point of the battery glyph, in symbol_nerdfont_<icon_px> */
    bool        inverted;       /* white on black over the whole box: a battery under 15 % */
    char        pct[8];         /* "86%", "100%", "--%", "ERR" */
    char        volt[12];       /* "4.03V", "--V" */
} battery_display_view_t;

/* What the box shows. The glyph and the inversion follow the rounded percentage, so that what is written is what
 * decides (69.6 reads "70%" and shows the full battery), as in the side bar. Without a reading (NONE, ERROR) the
 * glyph is the empty one and the box is NOT inverted: an unknown level is not an alarm. `volt_known` false, or a voltage
 * that is not a plausible number, gives "--V". */
void battery_display_view(battery_display_reading_t reading, float pct, bool volt_known, float volt, battery_display_view_t *out);

#ifdef __cplusplus
}
#endif

#endif /* BATTERY_DISPLAY_MODEL_H */
