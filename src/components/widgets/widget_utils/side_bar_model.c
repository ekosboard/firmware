#include "side_bar_model.h"

#include <stddef.h>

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
