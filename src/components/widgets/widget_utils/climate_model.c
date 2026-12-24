#include "climate_model.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

climate_class_t climate_model_class(int width, int height)
{
    if (width >= 400 && height >= 320)
        return CLIMATE_CLASS_L;
    if (width >= 400 && height >= 240)
        return CLIMATE_CLASS_M;
    return CLIMATE_CLASS_S;
}

/* Heights of the elements of the design (SPEC 8.2): the bottom of each one is anchored to the bottom of the box,
 * so its top is height - bottom - h. Reference sizes are checked in the host test. */
#define S_WORD_H        22
#define S_WORD_BOTTOM   8
#define S_SEG_W         14
#define S_SEG_H         10
#define S_SEG_BOTTOM    13
#define S_SEG_STEP      18
#define S_SEG_LAST_RIGHT 16                     /* the last segment ends 16 px from the right edge */

#define M_LABEL_H       22
#define M_LABEL_BOTTOM  11
#define M_WORD_H        26
#define M_WORD_BOTTOM   8
#define M_SEG_H         12
#define M_SEG_BOTTOM    15
#define M_SEG_X0        106
#define M_SEG_GAP       6
#define M_SEG_RESERVE   260                     /* seg_w = (width - 260) / 4 */

#define L_RULE_H        2
#define L_RULE_BOTTOM   78
#define L_LABEL_H       22
#define L_LABEL_BOTTOM  41
#define L_WORD_H        26
#define L_WORD_BOTTOM   39
#define L_SEG_H         12
#define L_SEG_BOTTOM    18
#define L_SEG_X0        16
#define L_SEG_GAP       8
#define L_SEG_RESERVE   56                      /* seg_w = (width - 56) / 4 */

void climate_model_air_layout(climate_class_t cls, int width, int height, climate_air_layout_t *out)
{
    memset(out, 0, sizeof(*out));

    if (cls == CLIMATE_CLASS_S)
    {
        out->word_right = false;
        out->word_inset = 15;
        out->word_y = (int16_t)(height - S_WORD_BOTTOM - S_WORD_H);
        for (int i = 0; i < 4; i++)
            out->seg[i] = (climate_rect_t){ (int16_t)(width - (S_SEG_LAST_RIGHT + S_SEG_W) - 3 * S_SEG_STEP + S_SEG_STEP * i),
                                            (int16_t)(height - S_SEG_BOTTOM - S_SEG_H), S_SEG_W, S_SEG_H };
        return;
    }

    out->has_label = true;
    out->word_right = true;
    out->word_inset = 15;
    if (cls == CLIMATE_CLASS_M)
    {
        int seg_w = (width - M_SEG_RESERVE) / 4;
        out->label_x = 16;
        out->label_y = (int16_t)(height - M_LABEL_BOTTOM - M_LABEL_H);
        out->word_y = (int16_t)(height - M_WORD_BOTTOM - M_WORD_H);
        for (int i = 0; i < 4; i++)
            out->seg[i] = (climate_rect_t){ (int16_t)(M_SEG_X0 + (seg_w + M_SEG_GAP) * i),
                                            (int16_t)(height - M_SEG_BOTTOM - M_SEG_H), (int16_t)seg_w, M_SEG_H };
        return;
    }

    int seg_w = (width - L_SEG_RESERVE) / 4;
    out->has_rule = true;
    out->rule = (climate_rect_t){ 16, (int16_t)(height - L_RULE_BOTTOM - L_RULE_H), (int16_t)(width - 32), L_RULE_H };
    out->label_x = 16;
    out->label_y = (int16_t)(height - L_LABEL_BOTTOM - L_LABEL_H);
    out->word_y = (int16_t)(height - L_WORD_BOTTOM - L_WORD_H);
    for (int i = 0; i < 4; i++)
        out->seg[i] = (climate_rect_t){ (int16_t)(L_SEG_X0 + (seg_w + L_SEG_GAP) * i),
                                        (int16_t)(height - L_SEG_BOTTOM - L_SEG_H), (int16_t)seg_w, L_SEG_H };
}

climate_top_layout_t climate_model_top_layout(climate_class_t cls)
{
    switch (cls)
    {
    case CLIMATE_CLASS_S:
        return (climate_top_layout_t){ .temp_y = 41, .temp_unit_y = 49, .row_y = 106 };
    case CLIMATE_CLASS_M:
        return (climate_top_layout_t){ .temp_y = 35, .temp_unit_y = 46, .row_label_y = 140, .row_y = 152,
                                       .hum_unit_y = 172, .press_unit_y = 177 };
    default:
        return (climate_top_layout_t){ .temp_y = 41, .temp_unit_y = 52, .row_label_y = 155, .row_y = 174,
                                       .hum_unit_y = 194, .press_unit_y = 199 };
    }
}

bool climate_model_parse_units(const char *text, climate_units_t *out)
{
    *out = CLIMATE_UNITS_METRIC;
    if (text == NULL)
        return false;
    if (strcasecmp(text, "metric") == 0)
        return true;
    if (strcasecmp(text, "imperial") == 0)
    {
        *out = CLIMATE_UNITS_IMPERIAL;
        return true;
    }
    return false;
}

/* 1 inHg = 33.8638866667 hPa (conventional mercury, 0 C) */
#define HPA_PER_INHG    33.8638866667

static bool plausible(float t, float h, float p)
{
    if (isnan(t) || isnan(h) || isnan(p))
        return false;
    return t >= -40.0f && t <= 85.0f && h >= 0.0f && h <= 100.5f && p >= 300.0f && p <= 1100.0f;
}

void climate_model_build(climate_view_t *out, climate_state_t state, float temperature_c,
                         float humidity_pct, float pressure_hpa, climate_units_t units,
                         bool time_valid, const struct tm *local, time_format_t fmt, air_level_t air, bool has_gas)
{
    memset(out, 0, sizeof(*out));
    const bool imperial = (units == CLIMATE_UNITS_IMPERIAL);
    snprintf(out->temperature_unit, sizeof(out->temperature_unit), "%s", imperial ? CLIMATE_UNIT_TEMP_F : CLIMATE_UNIT_TEMP_C);
    snprintf(out->pressure_unit, sizeof(out->pressure_unit), "%s", imperial ? CLIMATE_UNIT_PRESS_INHG : CLIMATE_UNIT_PRESS_HPA);

    /* the band: none without a gas channel; "no data" when the sensor is absent or its reading is not usable
     * (decided below with the plausibility of the reading); calibrating when the level is not reliable yet */
    bool band = has_gas || state == CLIMATE_NO_SENSOR;

    if (state == CLIMATE_OK && !plausible(temperature_c, humidity_pct, pressure_hpa))
        state = CLIMATE_SENSOR_ERROR;

    if (state != CLIMATE_OK)
    {
        snprintf(out->temperature, sizeof(out->temperature), "%s", CLIMATE_DASHES);
        snprintf(out->humidity, sizeof(out->humidity), "%s", CLIMATE_DASHES);
        snprintf(out->pressure, sizeof(out->pressure), "%s", CLIMATE_DASHES);
        snprintf(out->time, sizeof(out->time), "%s", CLIMATE_NODATA);
        snprintf(out->time_compact, sizeof(out->time_compact), "%s", CLIMATE_NODATA);
        if (band)
        {
            out->air_state = CLIMATE_AIR_NODATA;
            snprintf(out->air_word, sizeof(out->air_word), "%s", CLIMATE_DASHES);
        }
        snprintf(out->status, sizeof(out->status), "%s", state == CLIMATE_NO_SENSOR ? "No sensor" : "Sensor error");
        return;
    }

    out->valid = true;
    /* the sensor is checked above in its own units; only the text changes here */
    const double shown = imperial ? (double)temperature_c * 1.8 + 32.0 : (double)temperature_c;
    if (shown < -9.9 || shown >= 99.95)     /* 99.95 and up would be "100.0" (5 characters) with a decimal */
        snprintf(out->temperature, sizeof(out->temperature), "%.0f", shown);
    else
        snprintf(out->temperature, sizeof(out->temperature), "%.1f", shown);
    snprintf(out->humidity, sizeof(out->humidity), "%.0f", humidity_pct);
    if (imperial)
        snprintf(out->pressure, sizeof(out->pressure), "%.2f", (double)pressure_hpa / HPA_PER_INHG);
    else
        snprintf(out->pressure, sizeof(out->pressure), "%.0f", pressure_hpa);

    /* out of range or no clock: both texts stay empty (time_format_hm() writes "" and returns false) */
    if (time_valid && local != NULL)
    {
        time_format_hm(out->time, sizeof(out->time), local->tm_hour, local->tm_min, fmt);
        time_format_hm_compact(out->time_compact, sizeof(out->time_compact), local->tm_hour, local->tm_min, fmt);
    }

    if (!band)
        return;
    if (air >= AIR_POOR && air <= AIR_EXCELLENT)
    {
        out->air_state = CLIMATE_AIR_LEVEL;
        out->air_filled = (int)air;
        snprintf(out->air_word, sizeof(out->air_word), "%s", air_level_word(air));
    }
    else
    {
        out->air_state = CLIMATE_AIR_CALIBRATING;       /* not reliable yet: never a level by default */
        snprintf(out->air_word, sizeof(out->air_word), "%s", CLIMATE_AIR_CALIBRATING_WORD);
    }
}
