#include "air_quality.h"
#include <math.h>

void air_relative_init(air_state_t *state, float baseline_ohm, uint32_t baseline_span_s)
{
    state->baseline_ohm = (isfinite(baseline_ohm) && baseline_ohm > 0.0f) ? baseline_ohm : 0.0f;
    state->baseline_span_s = state->baseline_ohm > 0.0f ? baseline_span_s : 0;
    state->samples = 0;
    state->warmup_s = 0;
}

air_level_t air_relative_update(air_state_t *state, float gas_ohm, uint32_t dt_s)
{
    if (!isfinite(gas_ohm) || gas_ohm <= 0.0f)
        return AIR_NOT_READY;

    if (state->samples > 0)
    {
        state->warmup_s += dt_s;
        state->baseline_span_s += dt_s;
    }
    state->samples++;

    if (state->baseline_ohm <= 0.0f || gas_ohm > state->baseline_ohm)
    {
        state->baseline_ohm = gas_ohm;              /* the best air so far */
    }
    else if (dt_s > 0)
    {
        /* decay towards the current reading: the baseline follows a sensor that drifts down */
        float keep = powf(0.5f, (float)dt_s / AIR_BASELINE_HALF_LIFE_S);
        state->baseline_ohm = gas_ohm + (state->baseline_ohm - gas_ohm) * keep;
    }

    if (state->samples < AIR_WARMUP_SAMPLES || state->warmup_s < AIR_WARMUP_S ||
            state->baseline_span_s < AIR_BASELINE_MIN_S)
        return AIR_NOT_READY;

    float ratio = gas_ohm / state->baseline_ohm;
    if (ratio >= AIR_RATIO_EXCELLENT)
        return AIR_EXCELLENT;
    if (ratio >= AIR_RATIO_GOOD)
        return AIR_GOOD;
    if (ratio >= AIR_RATIO_FAIR)
        return AIR_FAIR;
    return AIR_POOR;
}

const char *air_level_word(air_level_t level)
{
    switch (level)
    {
    case AIR_POOR:      return "Poor";
    case AIR_FAIR:      return "Fair";
    case AIR_GOOD:      return "Good";
    case AIR_EXCELLENT: return "Excellent";
    default:            return "\xE2\x80\x93\xE2\x80\x93";
    }
}

bool air_relative_should_save(const air_state_t *state, float saved_baseline_ohm, uint32_t saved_span_s)
{
    if (state->baseline_ohm <= 0.0f)
        return false;
    if (saved_baseline_ohm <= 0.0f)
        return true;
    float change = fabsf(state->baseline_ohm - saved_baseline_ohm) / saved_baseline_ohm;
    return change > 0.05f || state->baseline_span_s >= saved_span_s + 1800;
}
