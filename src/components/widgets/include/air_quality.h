#ifndef AIR_QUALITY_H
#define AIR_QUALITY_H

/*
 * RELATIVE air level from the gas resistance of a BME68x/BME690. No ESP-IDF, no LVGL: checked on the host.
 *
 * What this is NOT: an air quality index. The sensor gives a resistance in ohms (a higher value means fewer
 * volatile compounds); turning it into an absolute index needs Bosch's closed BSEC library, which we do not
 * use. What this computes is how the air compares with the best air this sensor saw recently, in four steps
 * (Poor, Fair, Good, Excellent). It says "worse or better than usual here", not "healthy" or "unhealthy".
 *
 * Method
 *   - baseline: the best recent resistance. A better reading replaces it at once; otherwise it decays
 *     with a half-life of AIR_BASELINE_HALF_LIFE_S (a few days of unchanged air bring the level back to
 *     "Excellent": the sensor drifts, and a window that stayed closed for a day should not read Poor forever).
 *   - level: ratio = resistance / baseline, cut at AIR_RATIO_EXCELLENT / _GOOD / _FAIR (below: Poor).
 *   - NOT READY (the widget shows "--" and four empty segments) until BOTH hold:
 *       warm-up : AIR_WARMUP_SAMPLES valid readings over at least AIR_WARMUP_S since the sensor was powered
 *                 (the plate and the sensor need time after power-up: early readings are low and rise);
 *       baseline: AIR_BASELINE_MIN_S seconds of observation behind the baseline (kept in NVS, so a reset
 *                 does not start it again; a first start waits this long before showing any level).
 *
 * Limits (also in the report): humidity moves the resistance (not compensated here), a box that heats up
 * or a heat source nearby changes it, the sensor drifts for days after the first power-up, and the levels
 * are cuts of a ratio that were not calibrated against a reference instrument.
 * All the constants are PROVISIONAL: the warm-up has to be measured on the board.
 */

#include <stdbool.h>
#include <stdint.h>

#define AIR_BASELINE_HALF_LIFE_S    (72.0f * 3600.0f)   /* the baseline halves its distance to the current air in 3 days */
#define AIR_WARMUP_SAMPLES          5                   /* valid readings since power-up before a level is shown */
#define AIR_WARMUP_S                1200                /* and at least this long (20 min) since the first one */
#define AIR_BASELINE_MIN_S          7200                /* observation behind the baseline before a level is shown (2 h) */
#define AIR_RATIO_EXCELLENT         0.80f
#define AIR_RATIO_GOOD              0.55f
#define AIR_RATIO_FAIR              0.30f

typedef enum {
    AIR_NOT_READY = 0,
    AIR_POOR      = 1,
    AIR_FAIR      = 2,
    AIR_GOOD      = 3,
    AIR_EXCELLENT = 4,
} air_level_t;

typedef struct air_state_s {
    float       baseline_ohm;       /* best recent resistance, 0 = none yet. Kept in NVS. */
    uint32_t    baseline_span_s;    /* seconds of observation behind the baseline. Kept in NVS. */
    uint32_t    samples;            /* valid readings since power-up (not kept) */
    uint32_t    warmup_s;           /* seconds since the first valid reading since power-up (not kept) */
} air_state_t;

#ifdef __cplusplus
extern "C" {
#endif

    /** Starts a power session: the baseline (0 and 0 when there is none) comes from NVS, the warm-up restarts. */
    void        air_relative_init(air_state_t *state, float baseline_ohm, uint32_t baseline_span_s);

    /**
     * Feeds one reading.
     *
     * @param gas_ohm resistance in ohms. A value that is not a number, or not above 0 (the provider gives 0
     *                when the reading is not valid), counts for nothing: the state is unchanged.
     * @param dt_s    seconds since the previous valid reading (0 for the first one; the caller clamps).
     * @return the level, AIR_NOT_READY while the warm-up or the baseline is not over.
     */
    air_level_t air_relative_update(air_state_t *state, float gas_ohm, uint32_t dt_s);

    /** "Poor", "Fair", "Good", "Excellent"; "--" for AIR_NOT_READY (two en dashes, as the design). */
    const char *air_level_word(air_level_t level);

    /** True when the part kept in NVS moved enough to be worth a write (5 % on the baseline, 30 min of span). */
    bool        air_relative_should_save(const air_state_t *state, float saved_baseline_ohm, uint32_t saved_span_s);

#ifdef __cplusplus
}
#endif

#endif
