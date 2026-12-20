#include "battery_display_model.h"
#include "side_bar_model.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* See battery_display_model.h. Numbers of the layouts: design SPEC 8.6, "Positions par classe et par variante". */

battery_display_class_t battery_display_class(int w, int h)
{
    if (w >= BATTERY_DISPLAY_M_W && h >= BATTERY_DISPLAY_M_H)
        return BATTERY_DISPLAY_M;
    if (w >= BATTERY_DISPLAY_S_W && h >= BATTERY_DISPLAY_S_H)
        return BATTERY_DISPLAY_S;
    return BATTERY_DISPLAY_MINI;
}

bool battery_display_show_voltage(const char *value)
{
    return value == NULL || strcmp(value, "false") != 0;
}

/* Top of a row `row_h` high, centred in what is left of a box `h` high once the frame is out. */
static int centred_y(int h, int frame, int row_h)
{
    int y = (h - frame - row_h) / 2;

    return y < 0 ? 0 : y;
}

void battery_display_layout(int w, int h, int frame, bool show_voltage, battery_display_layout_t *out)
{
    *out = (battery_display_layout_t){ 0 };
    out->cls = battery_display_class(w, h);

    switch (out->cls)
    {
    case BATTERY_DISPLAY_MINI:
        out->icon_px = 24;
        out->pct_px = 24;
        out->icon_x = BATTERY_DISPLAY_MARGIN_MINI;
        out->icon_y = 8;
        out->pct_x = 41;
        out->pct_y = 5;
        break;

    case BATTERY_DISPLAY_S:
        out->icon_px = 32;
        out->pct_px = 32;
        out->icon_x = BATTERY_DISPLAY_MARGIN;
        out->pct_x = 56;
        if (show_voltage)
        {
            out->icon_y = 18;
            out->pct_y = 15;
            out->has_volt = true;
            out->volt_px = 22;
            out->volt_x = 15;
            out->volt_y = 52;
        }
        else
        {
            out->pct_y = centred_y(h, frame, BATTERY_DISPLAY_S_PCT_H);
            out->icon_y = out->pct_y + 3;       /* the glyph box sits 3 px under the text box in this class */
        }
        break;

    case BATTERY_DISPLAY_M:
        out->icon_px = 48;
        out->pct_px = 64;
        out->icon_x = BATTERY_DISPLAY_MARGIN;
        out->pct_x = 77;
        if (show_voltage)
        {
            out->icon_y = 15;
            out->pct_y = 1;
            out->has_volt = true;
            out->volt_px = 24;
            out->volt_x = 15;
            out->volt_y = 96;
            out->has_rule = true;
            out->rule_x = BATTERY_DISPLAY_MARGIN;
            out->rule_y = 82;
            out->rule_w = w - 2 * BATTERY_DISPLAY_MARGIN;       /* stretches to 16 px from the right edge */
            out->rule_h = 2;
        }
        else
        {
            out->pct_y = centred_y(h, frame, BATTERY_DISPLAY_M_PCT_H);
            out->icon_y = out->pct_y + 14;      /* the glyph box sits 14 px under the text box in this class */
        }
        break;
    }
}

/* A voltage the board can measure: a finite number of volts, not negative, two digits at most before the point. */
static bool volt_plausible(float v)
{
    return isfinite(v) && v >= 0.0f && v < 100.0f;
}

void battery_display_view(battery_display_reading_t reading, float pct, bool volt_known, float volt, battery_display_view_t *out)
{
    side_bar_battery_t b;

    *out = (battery_display_view_t){ 0 };

    switch (reading)
    {
    case BATTERY_DISPLAY_READING_OK:
        side_bar_battery_state(true, pct, &b);      /* NaN comes back as "no reading": "--%", empty glyph, not inverted */
        out->glyph = b.glyph;
        out->inverted = b.inverted;
        snprintf(out->pct, sizeof(out->pct), "%s", b.text);
        break;

    case BATTERY_DISPLAY_READING_ERROR:
        out->glyph = SIDE_BAR_GLYPH_BAT_EMPTY;
        snprintf(out->pct, sizeof(out->pct), "ERR");
        volt_known = false;
        break;

    case BATTERY_DISPLAY_READING_NONE:
    default:
        out->glyph = SIDE_BAR_GLYPH_BAT_EMPTY;
        snprintf(out->pct, sizeof(out->pct), "--%%");
        volt_known = false;
        break;
    }

    if (volt_known && volt_plausible(volt))
        snprintf(out->volt, sizeof(out->volt), "%.2fV", (double)volt);
    else
        snprintf(out->volt, sizeof(out->volt), "--V");
}
