#include "simple_date_model.h"
#include <string.h>

/* See simple_date_model.h. The numbers are those of the tables of SPEC 8.5, one row per class; nothing is computed but the width of the rule. */

simple_date_class_t simple_date_class(int w, int h)
{
    return (w >= SIMPLE_DATE_M_MIN_W && h >= SIMPLE_DATE_M_MIN_H) ? SIMPLE_DATE_M : SIMPLE_DATE_S;
}

void simple_date_layout(int w, int h, bool nodata, simple_date_layout_t *out)
{
    memset(out, 0, sizeof(*out));
    out->cls = simple_date_class(w, h);
    out->rule_x = SIMPLE_DATE_RULE_MARGIN;
    out->rule_w = w > 2 * SIMPLE_DATE_RULE_MARGIN ? w - 2 * SIMPLE_DATE_RULE_MARGIN : 0;
    out->rule_h = SIMPLE_DATE_RULE_H;

    if (out->cls == SIMPLE_DATE_M)
    {
        out->weekday_px = 28;
        out->day_px = 128;
        out->weekday_x = nodata ? 14 : 15;      /* "--" starts one pixel further left than a letter does */
        out->weekday_y = 12;
        out->day_x = 10;
        out->day_y = 52;
        out->rule_y = 56;
    }
    else
    {
        out->weekday_px = 24;
        out->day_px = 96;
        out->weekday_x = 15;
        out->weekday_y = 13;
        out->day_x = 12;
        out->day_y = 54;
        out->rule_y = 54;
    }
}

void simple_date_view(time_t now, simple_date_view_t *out)
{
    memset(out, 0, sizeof(*out));
    strcpy(out->weekday, "--");
    strcpy(out->day, "--");

    /* A clock that was never set. The test is the one the widget always had. */
    if (now < SIMPLE_DATE_MIN_EPOCH)
        return;

    struct tm tm;
    if (localtime_r(&now, &tm) == NULL)
        return;

    char weekday[SIMPLE_DATE_WEEKDAY_LEN];
    char day[SIMPLE_DATE_DAY_LEN];

    /* %A: the whole name of the day in the language of the board (English on the C locale); %d: the day of the month on two digits,
     * with the zero in front ("03"). A name that does not fit is no name: the dashes stay (strftime() returns 0 and its buffer is
     * unspecified then). */
    if (strftime(weekday, sizeof(weekday), "%A", &tm) == 0 || strftime(day, sizeof(day), "%d", &tm) == 0)
        return;

    strcpy(out->weekday, weekday);
    strcpy(out->day, day);
    out->has_data = true;
}
