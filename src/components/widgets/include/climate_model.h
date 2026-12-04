#ifndef CLIMATE_MODEL_H
#define CLIMATE_MODEL_H

/*
 * Data side of the indoor climate widget: what to show, as plain strings, and which layout class fits a box.
 * No LVGL, no ESP-IDF: the drawing (widget/indoor_climate.c) copies these strings into labels, so the look can
 * change without touching the logic, and this file is checked on the host.
 */

#include <stdbool.h>
#include <time.h>
#include "air_quality.h"

#define CLIMATE_DASHES      "\xE2\x80\x93\xE2\x80\x93"      /* "--" of the design: two en dashes */
#define CLIMATE_NODATA      "No data"

/* Layout classes of the design (SPEC 8.2): S 200x160, M 400x240, L 400x320 (with an air band). */
typedef enum {
    CLIMATE_CLASS_S,
    CLIMATE_CLASS_M,
    CLIMATE_CLASS_L,
} climate_class_t;

typedef enum {
    CLIMATE_NO_SENSOR,          /* no provider answers: no sensor on the board */
    CLIMATE_SENSOR_ERROR,       /* a sensor is there but the reading failed or is not plausible */
    CLIMATE_OK,
} climate_state_t;

typedef struct climate_view_s {
    bool    valid;              /* false: "no data" state, every value is the dashes */
    char    temperature[8];     /* "21.5", "-12", dashes */
    char    humidity[8];        /* "48", dashes */
    char    pressure[8];        /* "1013", dashes */
    char    time[8];            /* "14:05" (time of the measurement), "" when the clock is not set, "No data" when not valid */
    int     air_level;          /* air_level_t: 0 = not ready, 1 to 4 */
    char    air_word[12];       /* "Poor" ... "Excellent", dashes when not ready */
    char    status[16];         /* "", "No sensor", "Sensor error": for the log, not drawn */
} climate_view_t;

#ifdef __cplusplus
extern "C" {
#endif

    /** The largest class that fits in a box of width x height. L needs a gas channel (BME68x/BME690). */
    climate_class_t climate_model_class(int width, int height, bool has_gas);

    /**
     * Builds what the widget shows (degrees Celsius, hPa).
     *
     * @param out           result, always filled.
     * @param state         what the sensor gave.
     * @param temperature_c degrees Celsius (used when state is CLIMATE_OK).
     * @param humidity_pct  relative humidity in percent.
     * @param pressure_hpa  pressure in hPa.
     * @param time_valid    the system clock holds a real date: `local` is the time of the measurement.
     * @param local         local time of the measurement (used when time_valid).
     * @param air           the relative air level (AIR_NOT_READY when there is none or not yet).
     *
     * A reading outside what a sensor can give (temperature -40..85, humidity 0..100, pressure 300..1100 hPa,
     * or not a number) turns the state into CLIMATE_SENSOR_ERROR: a made-up value is never shown. The
     * temperature has one decimal, none below -9.9 degrees; humidity and pressure are whole numbers.
     */
    void    climate_model_build(climate_view_t *out, climate_state_t state, float temperature_c,
                                float humidity_pct, float pressure_hpa, bool time_valid,
                                const struct tm *local, air_level_t air);

#ifdef __cplusplus
}
#endif

#endif
