#include "side_bar_model.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>

/* ───────────────────────── navigation geometry ───────────────────────── */

void side_bar_nav_layout(int n, side_bar_nav_t *out)
{
    *out = (side_bar_nav_t){ 0 };

    if (n > SIDE_BAR_MAX_SCREENS)
        n = SIDE_BAR_MAX_SCREENS;
    if (n < 2)
        return;                                     /* one screen: no navigation at all */

    out->show = true;
    out->n = n;

    /* centre of box i: 241 + (i - (n - 1) / 2) * 56, written without the half: 241 + (2 i - (n - 1)) * 28 */
    for (int i = 0; i < n; i++)
        out->box_cy[i] = (int16_t)(SIDE_BAR_BOX_MID_Y + (2 * i - (n - 1)) * (SIDE_BAR_BOX_PITCH / 2));

    out->up_cy = (int16_t)(out->box_cy[0] - SIDE_BAR_ARROW_GAP);
    out->down_cy = (int16_t)(out->box_cy[n - 1] + SIDE_BAR_ARROW_GAP);

    out->tap_up = (side_bar_rect_t){ 0, (int16_t)(out->up_cy - SIDE_BAR_TAP_ARROW_H / 2), SIDE_BAR_WIDTH, SIDE_BAR_TAP_ARROW_H };
    out->tap_down = (side_bar_rect_t){ 0, (int16_t)(out->down_cy - SIDE_BAR_TAP_ARROW_H / 2), SIDE_BAR_WIDTH, SIDE_BAR_TAP_ARROW_H };
    for (int i = 0; i < n; i++)
        out->tap_case[i] = (side_bar_rect_t){ 0, (int16_t)(out->box_cy[i] - SIDE_BAR_TAP_CASE_H / 2), SIDE_BAR_WIDTH, SIDE_BAR_TAP_CASE_H };
}

/* ───────────────────────── which screens, what a tap does ───────────────────────── */

int side_bar_nav_collect(const bool *configured, int count, uint8_t *screens, int max)
{
    int n = 0;

    if (configured == NULL || screens == NULL)
        return 0;
    for (int i = 0; i < count && n < max; i++)
    {
        if (configured[i])
            screens[n++] = (uint8_t)i;
    }
    return n;
}

int side_bar_nav_rank(const uint8_t *screens, int n, int screen)
{
    for (int i = 0; i < n; i++)
    {
        if (screens[i] == screen)
            return i;
    }
    return -1;
}

int side_bar_tap_target(const uint8_t *screens, int n, int current_screen, int tap)
{
    if (screens == NULL || n < 2)
        return -1;

    int target;
    if (tap == SIDE_BAR_TAP_PREV || tap == SIDE_BAR_TAP_NEXT)
    {
        int rank = side_bar_nav_rank(screens, n, current_screen);
        if (rank < 0)
            return -1;
        int step = (tap == SIDE_BAR_TAP_NEXT) ? 1 : n - 1;
        target = screens[(rank + step) % n];
    }
    else if (tap >= 0 && tap < n)
    {
        target = screens[tap];
    }
    else
    {
        return -1;
    }

    return (target == current_screen) ? -1 : target;
}

int side_bar_ink_left(int centre, int ink_w)
{
    return centre - ink_w / 2;
}

/* ───────────────────────── STATUS: the battery ───────────────────────── */

void side_bar_battery_state(bool known, float pct, side_bar_battery_t *out)
{
    *out = (side_bar_battery_t){ 0 };

    if (!known || isnan(pct))
    {
        out->pct = -1;
        out->glyph = SIDE_BAR_GLYPH_BAT_EMPTY;
        snprintf(out->text, sizeof(out->text), "--%%");
        return;
    }

    if (pct < 0.0f)
        pct = 0.0f;
    if (pct > 100.0f)
        pct = 100.0f;

    out->known = true;
    out->pct = (int)(pct + 0.5f);
    out->inverted = out->pct < SIDE_BAR_BAT_LOW;
    if (out->pct >= SIDE_BAR_BAT_FULL)
        out->glyph = SIDE_BAR_GLYPH_BAT_FULL;
    else if (out->pct >= SIDE_BAR_BAT_HALF)
        out->glyph = SIDE_BAR_GLYPH_BAT_HALF;
    else if (out->pct >= SIDE_BAR_BAT_LOW)
        out->glyph = SIDE_BAR_GLYPH_BAT_QUARTER;
    else
        out->glyph = SIDE_BAR_GLYPH_BAT_EMPTY;
    snprintf(out->text, sizeof(out->text), "%d%%", out->pct);
}

void side_bar_battery_layout(int text_w, int *icon_x, int *text_x)
{
    int total = SIDE_BAR_BAT_ICON_W + SIDE_BAR_BAT_GAP + text_w;
    int left = (2 * SIDE_BAR_CENTER_X + 1 - total) / 2;     /* floor(41.5 - total / 2) */

    if (left < 0)
        left = 0;
    *icon_x = left;
    *text_x = left + SIDE_BAR_BAT_ICON_W + SIDE_BAR_BAT_GAP;
}

int side_bar_utf8(uint32_t cp, char out[5])
{
    int n;

    if (cp < 0x80)
    {
        out[0] = (char)cp;
        n = 1;
    }
    else if (cp < 0x800)
    {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        n = 2;
    }
    else if (cp < 0x10000)
    {
        if (cp >= 0xD800 && cp <= 0xDFFF)
        {
            out[0] = '\0';
            return 0;
        }
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        n = 3;
    }
    else if (cp <= 0x10FFFF)
    {
        out[0] = (char)(0xF0 | (cp >> 18));
        out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[3] = (char)(0x80 | (cp & 0x3F));
        n = 4;
    }
    else
    {
        out[0] = '\0';
        return 0;
    }
    out[n] = '\0';
    return n;
}

/* ───────────────────────── STATUS: the alert box ───────────────────────── */

side_bar_alert_t side_bar_alert_choose(bool config_mode, bool sync_failed)
{
    if (sync_failed)
        return SIDE_BAR_ALERT_WIFI;
    return config_mode ? SIDE_BAR_ALERT_GEAR : SIDE_BAR_ALERT_NONE;
}

uint32_t side_bar_alert_glyph(side_bar_alert_t alert)
{
    switch (alert)
    {
        case SIDE_BAR_ALERT_GEAR:
            return SIDE_BAR_GLYPH_GEAR;
        case SIDE_BAR_ALERT_WIFI:
            return SIDE_BAR_GLYPH_WIFI_ALERT;
        default:
            return 0;
    }
}

/* ───────────────────────── LAST: the last refresh ───────────────────────── */

static const char *const MONTHS[12] = { "JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC" };

void side_bar_last_state(bool synced, const struct tm *local, time_format_t fmt, side_bar_last_t *out)
{
    *out = (side_bar_last_t){ 0 };

    if (!synced || local == NULL || local->tm_mon < 0 || local->tm_mon > 11 || local->tm_hour < 0 ||
            local->tm_hour > 23 || local->tm_min < 0 || local->tm_min > 59 || local->tm_mday < 1 || local->tm_mday > 31)
    {
        snprintf(out->time, sizeof(out->time), "--:--");
        snprintf(out->date, sizeof(out->date), "--");
        return;
    }

    out->valid = true;
    time_format_hm_compact(out->time, sizeof(out->time), local->tm_hour, local->tm_min, fmt);
    snprintf(out->date, sizeof(out->date), "%d %s", local->tm_mday, MONTHS[local->tm_mon]);
}

void side_bar_last_layout(int time_w, int date_w, int *icon_x, int *time_x, int *date_x)
{
    int total = SIDE_BAR_LAST_ICON_W + SIDE_BAR_LAST_GAP + time_w;
    int left = (2 * SIDE_BAR_CENTER_X + 1 - total) / 2;     /* floor(41.5 - total / 2) */
    int date = SIDE_BAR_CENTER_X - (date_w + 1) / 2;        /* the half of an odd width goes to the left */

    *icon_x = left < 0 ? 0 : left;
    *time_x = *icon_x + SIDE_BAR_LAST_ICON_W + SIDE_BAR_LAST_GAP;
    *date_x = date < 0 ? 0 : date;
}
