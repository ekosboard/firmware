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

bool clock_model_parse_show_date(const char *value)
{
    return value == NULL || strcmp(value, "false") != 0;
}

/* The numbers of one class. The `*_top` and `*_h` of the box without date are the ink of the digits (and of the line
 * under them) inside their label, measured on the Roboto Bold fonts: what has to be centred is what is seen. */
typedef struct {
    int     time_px, time_x, time_y;    /* the digits, under the rule */
    int     rule_y;
    int     weekday_px, weekday_x, weekday_y;   /* 0 px: no weekday apart (class S) */
    int     date_px, date_x, date_y;
    bool    date_bold, date_right;
    int     nodata_px, nodata_x, nodata_y;      /* "Time not synced" in the header, Regular */
    int     ampm_px, ampm_x, ampm_y;    /* in the header: ampm_x from the right edge, on the baseline of its line */
    int     ink_top, ink_h;             /* digits */
    int     gap;                        /* box without date: between the digits and the line under them */
    int     sub_ampm_px, sub_nodata_px; /* box without date: fonts of the line under the digits */
    int     sub_ampm_top, sub_ampm_h;
    int     sub_nodata_top, sub_nodata_h;
} clock_class_spec_t;

static const clock_class_spec_t CLASS_SPEC[] = {
    [CLOCK_CLASS_S] = {
        .time_px = 64, .time_x = 13, .time_y = 43, .rule_y = 44,
        .date_px = 22, .date_x = 15, .date_y = 12, .date_bold = true,
        .nodata_px = 22, .nodata_x = 15, .nodata_y = 12,
        .ampm_px = 22, .ampm_x = 15, .ampm_y = 12,
        .ink_top = 14, .ink_h = 48, .gap = 10,
        .sub_ampm_px = 22, .sub_ampm_top = 5, .sub_ampm_h = 16,
        .sub_nodata_px = 22, .sub_nodata_top = 5, .sub_nodata_h = 16,
    },
    [CLOCK_CLASS_M] = {
        .time_px = 96, .time_x = 12, .time_y = 46, .rule_y = 48,
        .weekday_px = 24, .weekday_x = 15, .weekday_y = 12,
        .date_px = 24, .date_x = 15, .date_y = 12, .date_right = true,
        .nodata_px = 24, .nodata_x = 16, .nodata_y = 12,
        .ampm_px = 18, .ampm_x = 15, .ampm_y = 17,
        .ink_top = 22, .ink_h = 70, .gap = 12,
        .sub_ampm_px = 24, .sub_ampm_top = 6, .sub_ampm_h = 17,
        .sub_nodata_px = 24, .sub_nodata_top = 6, .sub_nodata_h = 17,
    },
    [CLOCK_CLASS_L] = {
        .time_px = 128, .time_x = 10, .time_y = 94, .rule_y = 100,
        .weekday_px = 48, .weekday_x = 16, .weekday_y = 4,
        .date_px = 24, .date_x = 15, .date_y = 65,
        .nodata_px = 28, .nodata_x = 16, .nodata_y = 62,
        .ampm_px = 32, .ampm_x = 16, .ampm_y = 20,
        .ink_top = 28, .ink_h = 94, .gap = 14,
        .sub_ampm_px = 32, .sub_ampm_top = 8, .sub_ampm_h = 22,
        .sub_nodata_px = 28, .sub_nodata_top = 6, .sub_nodata_h = 20,
    },
};

int clock_model_ampm_px(clock_class_t cls, bool show_date)
{
    return show_date ? CLASS_SPEC[cls].ampm_px : CLASS_SPEC[cls].sub_ampm_px;
}

static clock_text_t text_at(int px, bool bold, bool from_right, int x, int y)
{
    return (clock_text_t){ .show = true, .bold = bold, .from_right = from_right, .px = px, .x = x, .y = y };
}

/* Centred in the width the frame leaves: the middle of that width is half a frame left of the middle of the box. */
static clock_text_t text_centred(int px, bool bold, int frame, int y)
{
    return (clock_text_t){ .show = true, .bold = bold, .centred = true, .px = px, .x = -(frame / 2), .y = y };
}

void clock_model_layout(int width, int height, int frame, bool show_date, bool valid, int ampm_w, clock_layout_t *out)
{
    memset(out, 0, sizeof(*out));
    out->cls = clock_model_class(width, height);

    const clock_class_spec_t *s = &CLASS_SPEC[out->cls];
    const bool ampm = valid && ampm_w > 0;

    if (show_date)
    {
        out->has_rule = true;
        out->rule_x = CLOCK_RULE_MARGIN;
        out->rule_y = s->rule_y;
        out->rule_w = width > 2 * CLOCK_RULE_MARGIN ? width - 2 * CLOCK_RULE_MARGIN : 0;
        out->rule_h = CLOCK_RULE_H;
        out->time = text_at(s->time_px, true, false, s->time_x, s->time_y);

        if (!valid)
        {
            out->date = text_at(s->nodata_px, false, false, s->nodata_x, s->nodata_y);
            return;
        }
        if (s->weekday_px != 0)
            out->weekday = text_at(s->weekday_px, true, false, s->weekday_x, s->weekday_y);

        /* class M: the date is stuck to the right edge, and AM/PM takes that edge: the date moves left of it */
        int date_x = s->date_x;
        if (ampm && s->date_right)
            date_x = s->ampm_x + ampm_w + CLOCK_AMPM_GAP;
        out->date = text_at(s->date_px, s->date_bold, s->date_right, date_x, s->date_y);
        if (ampm)
            out->ampm = text_at(s->ampm_px, true, true, s->ampm_x, s->ampm_y);
        return;
    }

    /* The time alone: the digits, and under them AM/PM or "Time not synced", centred in what the frame leaves, in height
     * and in width. */
    const bool under = ampm || !valid;
    const int under_top = valid ? s->sub_ampm_top : s->sub_nodata_top;
    const int under_h = valid ? s->sub_ampm_h : s->sub_nodata_h;
    const int block_h = s->ink_h + (under ? s->gap + under_h : 0);
    int top = (height - frame - block_h) / 2;

    if (top < 0)
        top = 0;
    out->time = text_centred(s->time_px, true, frame, top - s->ink_top);

    const int under_y = top + s->ink_h + s->gap - under_top;
    if (!valid)
        out->date = text_centred(s->sub_nodata_px, false, frame, under_y);
    else if (ampm)
        out->ampm = text_centred(s->sub_ampm_px, true, frame, under_y);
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
