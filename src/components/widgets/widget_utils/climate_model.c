#include "climate_model.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

climate_class_t climate_model_class(int width, int height, bool has_gas)
{
    if (width >= 400 && height >= 320 && has_gas)
        return CLIMATE_CLASS_L;
    if (width >= 400 && height >= 240)
        return CLIMATE_CLASS_M;
    return CLIMATE_CLASS_S;
}

static bool plausible(float t, float h, float p)
{
    if (isnan(t) || isnan(h) || isnan(p))
        return false;
    return t >= -40.0f && t <= 85.0f && h >= 0.0f && h <= 100.5f && p >= 300.0f && p <= 1100.0f;
}

void climate_model_build(climate_view_t *out, climate_state_t state, float temperature_c,
                         float humidity_pct, float pressure_hpa, bool time_valid,
                         const struct tm *local, air_level_t air)
{
    memset(out, 0, sizeof(*out));

    if (state == CLIMATE_OK && !plausible(temperature_c, humidity_pct, pressure_hpa))
        state = CLIMATE_SENSOR_ERROR;

    if (state != CLIMATE_OK)
    {
        snprintf(out->temperature, sizeof(out->temperature), "%s", CLIMATE_DASHES);
        snprintf(out->humidity, sizeof(out->humidity), "%s", CLIMATE_DASHES);
        snprintf(out->pressure, sizeof(out->pressure), "%s", CLIMATE_DASHES);
        snprintf(out->time, sizeof(out->time), "%s", CLIMATE_NODATA);
        snprintf(out->air_word, sizeof(out->air_word), "%s", CLIMATE_DASHES);
        snprintf(out->status, sizeof(out->status), "%s", state == CLIMATE_NO_SENSOR ? "No sensor" : "Sensor error");
        return;
    }

    out->valid = true;
    if (temperature_c < -9.9f)
        snprintf(out->temperature, sizeof(out->temperature), "%.0f", temperature_c);
    else
        snprintf(out->temperature, sizeof(out->temperature), "%.1f", temperature_c);
    snprintf(out->humidity, sizeof(out->humidity), "%.0f", humidity_pct);
    snprintf(out->pressure, sizeof(out->pressure), "%.0f", pressure_hpa);

    if (time_valid && local != NULL && local->tm_hour >= 0 && local->tm_hour <= 23 && local->tm_min >= 0 &&
            local->tm_min <= 59)
        snprintf(out->time, sizeof(out->time), "%02d:%02d", local->tm_hour, local->tm_min);

    out->air_level = (air >= AIR_POOR && air <= AIR_EXCELLENT) ? (int)air : (int)AIR_NOT_READY;
    snprintf(out->air_word, sizeof(out->air_word), "%s", air_level_word((air_level_t)out->air_level));
}
