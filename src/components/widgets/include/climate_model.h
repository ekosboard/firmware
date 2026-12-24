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
#include "time_format.h"

#define CLIMATE_DASHES      "\xE2\x80\x93\xE2\x80\x93"      /* "--" of the design: two en dashes */
#define CLIMATE_NODATA      "No data"

/* The unit setting of the widget (`units`: "metric" or "imperial"). Metric: degrees Celsius and hPa. Imperial: degrees
 * Fahrenheit and inHg. The humidity is a percentage and the gas level a relative word: the same in both. */
typedef enum {
    CLIMATE_UNITS_METRIC,
    CLIMATE_UNITS_IMPERIAL,
} climate_units_t;

#define CLIMATE_UNIT_TEMP_C     "\xC2\xB0" "C"
#define CLIMATE_UNIT_TEMP_F     "\xC2\xB0" "F"
#define CLIMATE_UNIT_PRESS_HPA  "hPa"
#define CLIMATE_UNIT_PRESS_INHG "inHg"

/* Layout classes of the design (SPEC 8.2): S 200x160, M 400x240, L 400x320. The air band exists in all three. */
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

/* What the air band shows. Priority: no data > calibrating > level. */
typedef enum {
    CLIMATE_AIR_NONE,           /* no band at all: the sensor has no gas channel (BME280) */
    CLIMATE_AIR_NODATA,         /* the word is the dashes, four empty frames */
    CLIMATE_AIR_CALIBRATING,    /* "Calibrating", four hatched frames: the level is not reliable yet. Never a default level */
    CLIMATE_AIR_LEVEL,          /* a word and air_filled full segments (1 to 4) */
} climate_air_state_t;

#define CLIMATE_AIR_CALIBRATING_WORD "Calibrating"

typedef struct climate_view_s {
    bool    valid;              /* false: "no data" state, every value is the dashes */
    char    temperature[8];     /* "21.5", "-12", "70.7", dashes */
    char    humidity[8];        /* "48", dashes */
    char    pressure[8];        /* "1013" (hPa), "29.92" (inHg), dashes */
    char    temperature_unit[4];    /* CLIMATE_UNIT_TEMP_C or _F: set in every state, so that the layout does not move */
    char    pressure_unit[8];       /* CLIMATE_UNIT_PRESS_HPA or _INHG */
    char    time[TIME_FORMAT_BUF];          /* "14:05" or "2:05 PM" (time of the measurement), "" when the clock is not set, "No data" when not valid */
    char    time_compact[TIME_FORMAT_BUF];  /* the same in the compact form ("2:05p"; as `time` in 24 h and in the other states): for a corner too narrow */
    climate_air_state_t air_state;
    int     air_filled;         /* full segments: 1 to 4 for CLIMATE_AIR_LEVEL, 0 otherwise */
    char    air_word[12];       /* "Poor" ... "Excellent", "Calibrating", dashes (no data) */
    char    status[16];         /* "", "No sensor", "Sensor error": for the log, not drawn */
} climate_view_t;

typedef struct { int16_t x, y, w, h; } climate_rect_t;

/* Where the air band is, relative to the top-left corner of the box. The band is anchored to the BOTTOM of the
 * box (a box taller than the reference only gains room between the values and the band); the widths follow the
 * width of the box. The label and the word are placed by their top edge (their height is `label_h`/`word_h`). */
typedef struct climate_air_layout_s {
    bool            has_rule;       /* L: the rule above the label */
    bool            has_label;      /* M, L: "Air quality" */
    bool            word_right;     /* word flush right (M, L) or flush left (S) */
    climate_rect_t  rule;
    int16_t         label_x, label_y;
    int16_t         word_inset, word_y;     /* distance from the right edge (word_right) or the left edge */
    climate_rect_t  seg[4];
} climate_air_layout_t;

/* Vertical positions (top edge of each label) of the part above the band, which depend on the class. */
typedef struct climate_top_layout_s {
    int16_t temp_y, temp_unit_y;
    int16_t row_label_y;            /* "Humidity", "Pressure" (M, L) */
    int16_t row_y;                  /* S: "48 %" and "1013 hPa" and the "No data" line; M, L: the big numbers */
    int16_t hum_unit_y, press_unit_y;   /* M, L */
} climate_top_layout_t;

#ifdef __cplusplus
extern "C" {
#endif

    /** Reads the `units` setting: "metric" or "imperial", any case. Anything else (NULL, empty, unknown) gives metric and
     *  false, so that an instance without the key, or with a value this firmware does not know, stays metric. */
    bool    climate_model_parse_units(const char *text, climate_units_t *out);

    /** The class of a box of width x height: L from 400x320, M from 400x240, S below. No dependency on the sensor. */
    climate_class_t climate_model_class(int width, int height);

    /** Positions of the air band in a box of width x height (class from climate_model_class). */
    void    climate_model_air_layout(climate_class_t cls, int width, int height, climate_air_layout_t *out);

    /** Positions of the top part of the widget in the class. */
    climate_top_layout_t climate_model_top_layout(climate_class_t cls);

    /**
     * Builds what the widget shows. The sensor values are always degrees Celsius and hPa; `units` says what is shown.
     *
     * @param out           result, always filled.
     * @param state         what the sensor gave.
     * @param temperature_c degrees Celsius (used when state is CLIMATE_OK).
     * @param humidity_pct  relative humidity in percent.
     * @param pressure_hpa  pressure in hPa.
     * @param units         metric (Celsius, hPa) or imperial (Fahrenheit, inHg).
     * @param time_valid    the system clock holds a real date: `local` is the time of the measurement.
     * @param local         local time of the measurement (used when time_valid).
     * @param fmt           how the time of the measurement is written: "14:05" (24 h) or "2:05 PM" (12 h); `time_compact`
     *                      holds "2:05p" in 12 h, for a corner too narrow for the full form.
     * @param air           the relative air level (AIR_NOT_READY when there is none or not yet).
     * @param has_gas       the sensor has a gas channel. Without one the band is not drawn (air_state NONE),
     *                      except when no sensor answers at all (CLIMATE_NO_SENSOR): the band then shows "no data"
     *                      like the rest of the widget.
     *
     * A reading outside what a sensor can give (temperature -40..85, humidity 0..100, pressure 300..1100 hPa,
     * or not a number) turns the state into CLIMATE_SENSOR_ERROR: a made-up value is never shown; the limits are those
     * of the sensor, so they do not depend on `units`. The temperature has one decimal, none below -9.9 degrees nor from
     * 99.95 degrees (the text stays at 4 characters at most: "-9.9", "85.0", "99.9", "185" F); the humidity is a whole
     * number; the pressure is a whole number in hPa and has 2 decimals in inHg.
     */
    void    climate_model_build(climate_view_t *out, climate_state_t state, float temperature_c,
                                float humidity_pct, float pressure_hpa, climate_units_t units,
                                bool time_valid, const struct tm *local, time_format_t fmt, air_level_t air, bool has_gas);

#ifdef __cplusplus
}
#endif

#endif
