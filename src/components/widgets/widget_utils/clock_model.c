#include "clock_model.h"
#include <stdio.h>
#include <string.h>

static const char *const WEEKDAYS[7] = {
    "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"
};

static const char *const MONTHS[12] = {
    "January", "February", "March", "April", "May", "June",
    "July", "August", "September", "October", "November", "December"
};

clock_class_t clock_model_class(int width, int height)
{
    if (width >= 360 && height >= 240)
        return CLOCK_CLASS_L;
    if (width >= 280 && height >= 160)
        return CLOCK_CLASS_M;
    return CLOCK_CLASS_S;
}

bool clock_model_parse_style(const char *value, bool *block)
{
    *block = false;
    if (value == NULL || value[0] == '\0' || strcmp(value, "paper") == 0)
        return true;
    if (strcmp(value, "block") == 0)
    {
        *block = true;
        return true;
    }
    return false;
}

void clock_model_build(clock_view_t *out, bool synced, const struct tm *local, time_format_t fmt)
{
    memset(out, 0, sizeof(*out));

    /* No real time: say so, never show a made-up one. A tm outside its ranges counts as no time too. */
    if (!synced || local == NULL || local->tm_hour < 0 || local->tm_hour > 23 || local->tm_min < 0 ||
            local->tm_min > 59 || local->tm_wday < 0 || local->tm_wday > 6 || local->tm_mon < 0 ||
            local->tm_mon > 11 || local->tm_mday < 1 || local->tm_mday > 31 ||
            local->tm_year < 70 || local->tm_year > 8099)
    {
        snprintf(out->time, sizeof(out->time), "%s", CLOCK_NODATA_TIME);
        snprintf(out->date_s, sizeof(out->date_s), "%s", CLOCK_NODATA_DATE);
        snprintf(out->date_m, sizeof(out->date_m), "%s", CLOCK_NODATA_DATE);
        snprintf(out->date_l, sizeof(out->date_l), "%s", CLOCK_NODATA_DATE);
        return;
    }

    out->valid = true;

    time_format_hm_parts(out->time, sizeof(out->time), out->ampm, sizeof(out->ampm), local->tm_hour, local->tm_min, fmt);
    snprintf(out->weekday, sizeof(out->weekday), "%s", WEEKDAYS[local->tm_wday]);
    snprintf(out->date_s, sizeof(out->date_s), "%.3s %d %.3s", WEEKDAYS[local->tm_wday], local->tm_mday,
            MONTHS[local->tm_mon]);
    snprintf(out->date_m, sizeof(out->date_m), "%d %.3s", local->tm_mday, MONTHS[local->tm_mon]);
    snprintf(out->date_l, sizeof(out->date_l), "%d %s %d", local->tm_mday, MONTHS[local->tm_mon],
            local->tm_year + 1900);
}
