/* Host test of climate_model.c: class limits, air band states, band positions (design SPEC 8.2, note of 2026-12-07). */
#include "climate_model.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures, checks;

#define CHECK(cond) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_INT(got, want) do { checks++; long g_ = (long)(got), w_ = (long)(want); \
    if (g_ != w_) { failures++; printf("FAIL %s:%d: %s = %ld, want %ld\n", __FILE__, __LINE__, #got, g_, w_); } } while (0)
#define CHECK_STR(got, want) do { checks++; if (strcmp((got), (want)) != 0) { failures++; \
    printf("FAIL %s:%d: %s = \"%s\", want \"%s\"\n", __FILE__, __LINE__, #got, (got), (want)); } } while (0)

static void test_class(void)
{
    /* exact limits: L from 400x320, M from 400x240, else S */
    CHECK_INT(climate_model_class(400, 320), CLIMATE_CLASS_L);
    CHECK_INT(climate_model_class(399, 320), CLIMATE_CLASS_S);
    CHECK_INT(climate_model_class(400, 319), CLIMATE_CLASS_M);
    CHECK_INT(climate_model_class(400, 240), CLIMATE_CLASS_M);
    CHECK_INT(climate_model_class(399, 240), CLIMATE_CLASS_S);
    CHECK_INT(climate_model_class(400, 239), CLIMATE_CLASS_S);
    CHECK_INT(climate_model_class(200, 160), CLIMATE_CLASS_S);
    CHECK_INT(climate_model_class(784, 295), CLIMATE_CLASS_M);      /* the desk board, screen 0 */
    CHECK_INT(climate_model_class(784, 320), CLIMATE_CLASS_L);
    CHECK_INT(climate_model_class(800, 480), CLIMATE_CLASS_L);
    CHECK_INT(climate_model_class(784, 158), CLIMATE_CLASS_S);
    CHECK_INT(climate_model_class(0, 0), CLIMATE_CLASS_S);
}

static climate_view_t build_u(climate_units_t u, climate_state_t st, float t, float h, float p, air_level_t air, bool gas)
{
    climate_view_t v;
    struct tm tm = { .tm_hour = 14, .tm_min = 5 };
    climate_model_build(&v, st, t, h, p, u, true, &tm, TIME_FORMAT_24H, air, gas);
    return v;
}

static climate_view_t build(climate_state_t st, float t, float h, float p, air_level_t air, bool gas)
{
    return build_u(CLIMATE_UNITS_METRIC, st, t, h, p, air, gas);
}

static void test_states(void)
{
    static const char *const words[] = { NULL, "Poor", "Fair", "Good", "Excellent" };
    for (int level = AIR_POOR; level <= AIR_EXCELLENT; level++)
    {
        climate_view_t v = build(CLIMATE_OK, 21.5f, 48, 1013, (air_level_t)level, true);
        CHECK(v.valid);
        CHECK_INT(v.air_state, CLIMATE_AIR_LEVEL);
        CHECK_INT(v.air_filled, level);
        CHECK_STR(v.air_word, words[level]);
    }

    /* calibrating: not ready, never a level by default; the three measures keep their values */
    climate_view_t c = build(CLIMATE_OK, 21.5f, 48, 1013, AIR_NOT_READY, true);
    CHECK(c.valid);
    CHECK_INT(c.air_state, CLIMATE_AIR_CALIBRATING);
    CHECK_INT(c.air_filled, 0);
    CHECK_STR(c.air_word, "Calibrating");
    CHECK_STR(c.temperature, "21.5");
    CHECK_STR(c.humidity, "48");
    CHECK_STR(c.pressure, "1013");

    /* an out-of-range level is not a level */
    climate_view_t o = build(CLIMATE_OK, 21.5f, 48, 1013, (air_level_t)7, true);
    CHECK_INT(o.air_state, CLIMATE_AIR_CALIBRATING);
    o = build(CLIMATE_OK, 21.5f, 48, 1013, (air_level_t)-1, true);
    CHECK_INT(o.air_state, CLIMATE_AIR_CALIBRATING);

    /* no data wins over everything: sensor error (even with a level given), implausible reading */
    climate_view_t e = build(CLIMATE_SENSOR_ERROR, 0, 0, 0, AIR_EXCELLENT, true);
    CHECK(!e.valid);
    CHECK_INT(e.air_state, CLIMATE_AIR_NODATA);
    CHECK_INT(e.air_filled, 0);
    CHECK_STR(e.air_word, CLIMATE_DASHES);
    CHECK_STR(e.time, CLIMATE_NODATA);
    climate_view_t b = build(CLIMATE_OK, 99.0f, 48, 1013, AIR_GOOD, true);      /* 99 C: implausible */
    CHECK(!b.valid);
    CHECK_INT(b.air_state, CLIMATE_AIR_NODATA);
    climate_view_t n = build(CLIMATE_OK, 21.5f, 48, 1013, AIR_NOT_READY, true);
    CHECK_INT(n.air_state, CLIMATE_AIR_CALIBRATING);

    /* no sensor at all: everything is "no data", the band too */
    climate_view_t ns = build(CLIMATE_NO_SENSOR, 0, 0, 0, AIR_NOT_READY, false);
    CHECK_INT(ns.air_state, CLIMATE_AIR_NODATA);
    CHECK_STR(ns.air_word, CLIMATE_DASHES);

    /* no gas channel (BME280): no band, whatever the level handed in and whatever the state */
    for (int level = AIR_NOT_READY; level <= AIR_EXCELLENT; level++)
    {
        climate_view_t g = build(CLIMATE_OK, 21.5f, 48, 1013, (air_level_t)level, false);
        CHECK(g.valid);
        CHECK_INT(g.air_state, CLIMATE_AIR_NONE);
        CHECK_INT(g.air_filled, 0);
        CHECK_STR(g.air_word, "");
    }
    climate_view_t ge = build(CLIMATE_SENSOR_ERROR, 0, 0, 0, AIR_NOT_READY, false);
    CHECK(!ge.valid);
    CHECK_INT(ge.air_state, CLIMATE_AIR_NONE);
    CHECK_STR(ge.air_word, "");
    CHECK_INT(ge.air_filled, 0);
}

static void check_rect(climate_rect_t r, int x, int y, int w, int h, int line)
{
    checks++;
    if (r.x != x || r.y != y || r.w != w || r.h != h)
    {
        failures++;
        printf("FAIL line %d: rect %d,%d %dx%d, want %d,%d %dx%d\n", line, r.x, r.y, r.w, r.h, x, y, w, h);
    }
}
#define RECT(r, x, y, w, h) check_rect((r), (x), (y), (w), (h), __LINE__)

static void test_layout_reference(void)
{
    climate_air_layout_t l;

    /* S 200x160: word left 15 / bottom 8 (42x22 at y 130), segments 14x10 at x 116, 134, 152, 170, y 137 */
    climate_model_air_layout(climate_model_class(200, 160), 200, 160, &l);
    CHECK(!l.has_rule); CHECK(!l.has_label); CHECK(!l.word_right);
    CHECK_INT(l.word_inset, 15); CHECK_INT(l.word_y, 130);
    RECT(l.seg[0], 116, 137, 14, 10); RECT(l.seg[1], 134, 137, 14, 10);
    RECT(l.seg[2], 152, 137, 14, 10); RECT(l.seg[3], 170, 137, 14, 10);

    /* M 400x240: label 16,207; segments 35x12 at x 106, 147, 188, 229, y 213; word right 15, y 206 */
    climate_model_air_layout(climate_model_class(400, 240), 400, 240, &l);
    CHECK(!l.has_rule); CHECK(l.has_label); CHECK(l.word_right);
    CHECK_INT(l.label_x, 16); CHECK_INT(l.label_y, 207);
    CHECK_INT(l.word_inset, 15); CHECK_INT(l.word_y, 206);
    RECT(l.seg[0], 106, 213, 35, 12); RECT(l.seg[1], 147, 213, 35, 12);
    RECT(l.seg[2], 188, 213, 35, 12); RECT(l.seg[3], 229, 213, 35, 12);

    /* L 400x320: rule 16,240 368x2; label 16,257; word right 15, y 255; segments 86x12 at x 16, 110, 204, 298, y 290 */
    climate_model_air_layout(climate_model_class(400, 320), 400, 320, &l);
    CHECK(l.has_rule); CHECK(l.has_label); CHECK(l.word_right);
    RECT(l.rule, 16, 240, 368, 2);
    CHECK_INT(l.label_x, 16); CHECK_INT(l.label_y, 257);
    CHECK_INT(l.word_inset, 15); CHECK_INT(l.word_y, 255);
    RECT(l.seg[0], 16, 290, 86, 12); RECT(l.seg[1], 110, 290, 86, 12);
    RECT(l.seg[2], 204, 290, 86, 12); RECT(l.seg[3], 298, 290, 86, 12);
}

static void test_layout_bigger_boxes(void)
{
    climate_air_layout_t l;

    /* the desk board: M 784x295. Everything anchored to the bottom: the 55 extra px stay above the band.
     * seg_w = (784 - 260) / 4 = 131, step 137 */
    climate_model_air_layout(climate_model_class(784, 295), 784, 295, &l);
    CHECK_INT(l.label_y, 295 - 240 + 207);
    CHECK_INT(l.word_y, 295 - 240 + 206);
    RECT(l.seg[0], 106, 268, 131, 12); RECT(l.seg[1], 243, 268, 131, 12);
    RECT(l.seg[2], 380, 268, 131, 12); RECT(l.seg[3], 517, 268, 131, 12);

    /* L 784x320: seg_w = (784 - 56) / 4 = 182, step 190, rule 752 wide */
    climate_model_air_layout(climate_model_class(784, 320), 784, 320, &l);
    RECT(l.rule, 16, 240, 752, 2);
    RECT(l.seg[0], 16, 290, 182, 12); RECT(l.seg[3], 586, 290, 182, 12);

    /* S in a 300x200 box (S, as the class is 400 wide at least for M): segments against the right edge */
    climate_model_air_layout(climate_model_class(300, 200), 300, 200, &l);
    RECT(l.seg[0], 216, 177, 14, 10); RECT(l.seg[3], 270, 177, 14, 10);
    CHECK_INT(l.seg[3].x + l.seg[3].w, 300 - 16);
    CHECK_INT(l.word_y, 200 - 8 - 22);

    /* widths round down; segments stay inside the box, 16 px from the right edge at most for M and L */
    for (int w = 400; w <= 800; w++)
    {
        for (int h = 240; h <= 480; h += 40)
        {
            climate_model_air_layout(climate_model_class(w, h), w, h, &l);
            CHECK(l.seg[3].x + l.seg[3].w <= w - 16);
            CHECK(l.seg[0].y + l.seg[0].h <= h - 15 + 1);
            CHECK(l.seg[0].w >= 35);
        }
    }
}

static void test_top_layout(void)
{
    climate_top_layout_t s = climate_model_top_layout(CLIMATE_CLASS_S);
    CHECK_INT(s.temp_y, 41); CHECK_INT(s.temp_unit_y, 49); CHECK_INT(s.row_y, 106);
    climate_top_layout_t m = climate_model_top_layout(CLIMATE_CLASS_M);
    CHECK_INT(m.temp_y, 35); CHECK_INT(m.temp_unit_y, 46); CHECK_INT(m.row_label_y, 140);
    CHECK_INT(m.row_y, 152); CHECK_INT(m.hum_unit_y, 172); CHECK_INT(m.press_unit_y, 177);
    /* L is unchanged by the design */
    climate_top_layout_t l = climate_model_top_layout(CLIMATE_CLASS_L);
    CHECK_INT(l.temp_y, 41); CHECK_INT(l.temp_unit_y, 52); CHECK_INT(l.row_label_y, 155);
    CHECK_INT(l.row_y, 174); CHECK_INT(l.hum_unit_y, 194); CHECK_INT(l.press_unit_y, 199);
    /* the top part ends above the band in the reference box of each class (M: the band's label starts at 207) */
    CHECK(m.press_unit_y + 22 <= 207);
    CHECK(l.press_unit_y + 22 <= 240);
}

/* ---------- the units setting (metric | imperial) ---------- */

static climate_view_t imp(float t, float h, float p)
{
    return build_u(CLIMATE_UNITS_IMPERIAL, CLIMATE_OK, t, h, p, AIR_GOOD, true);
}

static void test_parse_units(void)
{
    climate_units_t u;
    /* the two values, in any case */
    CHECK(climate_model_parse_units("metric", &u)); CHECK_INT(u, CLIMATE_UNITS_METRIC);
    CHECK(climate_model_parse_units("imperial", &u)); CHECK_INT(u, CLIMATE_UNITS_IMPERIAL);
    CHECK(climate_model_parse_units("Imperial", &u)); CHECK_INT(u, CLIMATE_UNITS_IMPERIAL);
    CHECK(climate_model_parse_units("IMPERIAL", &u)); CHECK_INT(u, CLIMATE_UNITS_IMPERIAL);
    CHECK(climate_model_parse_units("METRIC", &u)); CHECK_INT(u, CLIMATE_UNITS_METRIC);
    /* key absent (an instance written before the setting existed, NULL), empty, unknown: metric, and false */
    u = CLIMATE_UNITS_IMPERIAL;
    CHECK(!climate_model_parse_units(NULL, &u)); CHECK_INT(u, CLIMATE_UNITS_METRIC);
    u = CLIMATE_UNITS_IMPERIAL;
    CHECK(!climate_model_parse_units("", &u)); CHECK_INT(u, CLIMATE_UNITS_METRIC);
    u = CLIMATE_UNITS_IMPERIAL;
    CHECK(!climate_model_parse_units("standard", &u)); CHECK_INT(u, CLIMATE_UNITS_METRIC);
    u = CLIMATE_UNITS_IMPERIAL;
    CHECK(!climate_model_parse_units("imperial ", &u)); CHECK_INT(u, CLIMATE_UNITS_METRIC);
    u = CLIMATE_UNITS_IMPERIAL;
    CHECK(!climate_model_parse_units("fahrenheit", &u)); CHECK_INT(u, CLIMATE_UNITS_METRIC);
}

static void test_metric_unchanged(void)
{
    /* what the widget showed before the setting existed: the same text, and the same unit strings */
    climate_view_t v = build(CLIMATE_OK, 21.5f, 48, 1013, AIR_GOOD, true);
    CHECK_STR(v.temperature, "21.5"); CHECK_STR(v.humidity, "48"); CHECK_STR(v.pressure, "1013");
    CHECK_STR(v.temperature_unit, "\xC2\xB0" "C"); CHECK_STR(v.pressure_unit, "hPa");
    CHECK_STR(build(CLIMATE_OK, 85.0f, 48, 1013, AIR_GOOD, true).temperature, "85.0");
    CHECK_STR(build(CLIMATE_OK, -40.0f, 48, 1013, AIR_GOOD, true).temperature, "-40");
    CHECK_STR(build(CLIMATE_OK, -9.9f, 48, 1013, AIR_GOOD, true).temperature, "-9.9");
    CHECK_STR(build(CLIMATE_OK, -9.95f, 48, 1013, AIR_GOOD, true).temperature, "-10");
    CHECK_STR(build(CLIMATE_OK, -12.0f, 48, 1013, AIR_GOOD, true).temperature, "-12");
    CHECK_STR(build(CLIMATE_OK, 0.0f, 48, 300, AIR_GOOD, true).pressure, "300");
    CHECK_STR(build(CLIMATE_OK, 0.0f, 48, 1100, AIR_GOOD, true).pressure, "1100");
    CHECK_STR(build(CLIMATE_OK, 0.0f, 48, 1013.4f, AIR_GOOD, true).pressure, "1013");
    CHECK_STR(build(CLIMATE_OK, 0.0f, 48, 1013.6f, AIR_GOOD, true).pressure, "1014");
}

/* the time of the corner follows the time format; the 24 h text is the one it always was */
static climate_view_t at(int hour, int minute, bool valid_clock, time_format_t fmt, climate_state_t st)
{
    climate_view_t v;
    struct tm tm = { .tm_hour = hour, .tm_min = minute };
    climate_model_build(&v, st, 21.5f, 48, 1013, CLIMATE_UNITS_METRIC, valid_clock, &tm, fmt, AIR_GOOD, true);
    return v;
}

static void test_time_format(void)
{
    climate_view_t v = at(14, 5, true, TIME_FORMAT_24H, CLIMATE_OK);
    CHECK_STR(v.time, "14:05");
    CHECK_STR(v.time_compact, "14:05");                 /* 24 h: nothing to shorten */
    v = at(0, 0, true, TIME_FORMAT_24H, CLIMATE_OK);
    CHECK_STR(v.time, "00:00");
    v = at(9, 5, true, TIME_FORMAT_24H, CLIMATE_OK);
    CHECK_STR(v.time, "09:05");

    v = at(14, 5, true, TIME_FORMAT_12H, CLIMATE_OK);
    CHECK_STR(v.time, "2:05\xC2\xA0" "PM");
    CHECK_STR(v.time_compact, "2:05p");
    v = at(0, 0, true, TIME_FORMAT_12H, CLIMATE_OK);
    CHECK_STR(v.time, "12:00\xC2\xA0" "AM");
    CHECK_STR(v.time_compact, "12:00a");
    v = at(9, 5, true, TIME_FORMAT_12H, CLIMATE_OK);
    CHECK_STR(v.time, "9:05\xC2\xA0" "AM");
    v = at(12, 0, true, TIME_FORMAT_12H, CLIMATE_OK);
    CHECK_STR(v.time, "12:00\xC2\xA0" "PM");
    CHECK_STR(v.time_compact, "12:00p");
    v = at(23, 59, true, TIME_FORMAT_12H, CLIMATE_OK);
    CHECK_STR(v.time, "11:59\xC2\xA0" "PM");

    /* no clock, a time out of range: nothing is shown, never a made-up time (any format) */
    for (int f = 0; f < 2; f++)
    {
        v = at(14, 5, false, (time_format_t)f, CLIMATE_OK);
        CHECK_STR(v.time, "");
        CHECK_STR(v.time_compact, "");
        v = at(24, 0, true, (time_format_t)f, CLIMATE_OK);
        CHECK_STR(v.time, "");
        v = at(10, 60, true, (time_format_t)f, CLIMATE_OK);
        CHECK_STR(v.time, "");
        v = at(-1, 0, true, (time_format_t)f, CLIMATE_OK);
        CHECK_STR(v.time, "");

        /* no reading: "No data" in the corner whatever the format */
        v = at(14, 5, true, (time_format_t)f, CLIMATE_NO_SENSOR);
        CHECK_STR(v.time, CLIMATE_NODATA);
        CHECK_STR(v.time_compact, CLIMATE_NODATA);
    }

    /* every minute of the day: the text fits the buffer, 12 h never says hour 0 nor an hour above 12 */
    for (int h = 0; h < 24; h++)
        for (int m = 0; m < 60; m++)
        {
            v = at(h, m, true, TIME_FORMAT_12H, CLIMATE_OK);
            int hh = atoi(v.time);
            CHECK(hh >= 1 && hh <= 12);
            CHECK(strlen(v.time) <= 9 && strlen(v.time_compact) <= 6);
        }
}

static void test_imperial_values(void)
{
    climate_view_t v = imp(21.5f, 48, 1013);
    CHECK(v.valid);
    CHECK_STR(v.temperature, "70.7");               /* 21.5 C = 70.70 F */
    CHECK_STR(v.pressure, "29.91");                 /* 1013 hPa = 29.9139 inHg */
    CHECK_STR(v.humidity, "48");                    /* unchanged */
    CHECK_STR(v.temperature_unit, "\xC2\xB0" "F");
    CHECK_STR(v.pressure_unit, "inHg");
    CHECK_STR(v.time, "14:05");
    CHECK_INT(v.air_state, CLIMATE_AIR_LEVEL);      /* the air band does not depend on the units */
    CHECK_INT(v.air_filled, AIR_GOOD);
    CHECK_STR(v.air_word, "Good");

    CHECK_STR(imp(21.5f, 48, 1013.25f).pressure, "29.92");      /* standard atmosphere: 29.92 */
    CHECK_STR(imp(20.0f, 48, 1013).temperature, "68.0");
    CHECK_STR(imp(22.3f, 48, 1013).temperature, "72.1");        /* 72.14 */
    CHECK_STR(imp(22.4f, 48, 1013).temperature, "72.3");        /* 72.32 */
    CHECK_STR(imp(19.0f, 48, 1013).temperature, "66.2");

    /* zero and below */
    CHECK_STR(imp(0.0f, 48, 1013).temperature, "32.0");
    CHECK_STR(imp(-5.0f, 48, 1013).temperature, "23.0");
    CHECK_STR(imp(-17.7f, 48, 1013).temperature, "0.1");        /* 0.14 */
    CHECK_STR(imp(-18.0f, 48, 1013).temperature, "-0.4");
    CHECK_STR(imp(-20.0f, 48, 1013).temperature, "-4.0");
    CHECK_STR(imp(-22.5f, 48, 1013).temperature, "-8.5");
    CHECK_STR(imp(-23.0f, 48, 1013).temperature, "-9.4");
    /* the rule of the Celsius text, on the Fahrenheit value: no decimal below -9.9 */
    CHECK_STR(imp(-24.0f, 48, 1013).temperature, "-11");        /* -11.2 */
    CHECK_STR(imp(-30.0f, 48, 1013).temperature, "-22");
    CHECK_STR(imp(-23.3f, 48, 1013).temperature, "-10");        /* -9.94 */

    /* bottom of the range: -40 C = -40 F, 300 hPa = 8.86 inHg (the 4 characters of "-40" and "8.86" fit like "-40" and "300") */
    climate_view_t lo = imp(-40.0f, 0, 300);
    CHECK(lo.valid);
    CHECK_STR(lo.temperature, "-40"); CHECK_STR(lo.pressure, "8.86"); CHECK_STR(lo.humidity, "0");
    /* just below the limits of the sensor: no data, in both units */
    CHECK(!imp(-40.1f, 48, 1013).valid);
    CHECK(!imp(21.5f, 48, 299.9f).valid);

    /* top of the range: 85 C = 185 F, 1100 hPa = 32.48 inHg */
    climate_view_t hi = imp(85.0f, 100.0f, 1100);
    CHECK(hi.valid);
    CHECK_STR(hi.temperature, "185"); CHECK_STR(hi.pressure, "32.48"); CHECK_STR(hi.humidity, "100");
    CHECK(!imp(85.1f, 48, 1013).valid);                          /* 185.2 F would be a valid number, but the sensor cannot give it */
    CHECK(!imp(21.5f, 48, 1100.1f).valid);
    CHECK(!imp(21.5f, 100.6f, 1013).valid);

    /* the decimal goes at 99.95 F so that the text stays at 4 characters: "99.9", then "100" */
    CHECK_STR(imp(37.74f, 48, 1013).temperature, "99.9");       /* 99.93 */
    CHECK_STR(imp(37.76f, 48, 1013).temperature, "100");        /* 99.97 */
    CHECK_STR(imp(37.8f, 48, 1013).temperature, "100");         /* 100.04 */
    CHECK_STR(imp(40.0f, 48, 1013).temperature, "104");
    CHECK_STR(imp(50.0f, 48, 1013).temperature, "122");

    /* the pressure rounds to 2 decimals */
    CHECK_STR(imp(21.5f, 48, 1000.0f).pressure, "29.53");       /* 29.5300 */
    CHECK_STR(imp(21.5f, 48, 980.0f).pressure, "28.94");        /* 28.9374 */
    CHECK_STR(imp(21.5f, 48, 1030.0f).pressure, "30.42");       /* 30.4185 */
    CHECK_STR(imp(21.5f, 48, 600.0f).pressure, "17.72");        /* 17.7180: one digit less than the top */

    /* no data: the dashes as before, the units of the setting stay (the layout does not move) */
    climate_view_t e = build_u(CLIMATE_UNITS_IMPERIAL, CLIMATE_SENSOR_ERROR, 0, 0, 0, AIR_NOT_READY, true);
    CHECK(!e.valid);
    CHECK_STR(e.temperature, CLIMATE_DASHES); CHECK_STR(e.pressure, CLIMATE_DASHES); CHECK_STR(e.humidity, CLIMATE_DASHES);
    CHECK_STR(e.temperature_unit, "\xC2\xB0" "F"); CHECK_STR(e.pressure_unit, "inHg");
    climate_view_t n = build_u(CLIMATE_UNITS_IMPERIAL, CLIMATE_NO_SENSOR, 0, 0, 0, AIR_NOT_READY, false);
    CHECK(!n.valid); CHECK_STR(n.pressure_unit, "inHg");
    climate_view_t m = build_u(CLIMATE_UNITS_METRIC, CLIMATE_NO_SENSOR, 0, 0, 0, AIR_NOT_READY, false);
    CHECK_STR(m.temperature_unit, "\xC2\xB0" "C"); CHECK_STR(m.pressure_unit, "hPa");

    /* NaN is not a reading */
    CHECK(!imp(NAN, 48, 1013).valid);
    CHECK(!imp(21.5f, 48, NAN).valid);
}

/* Every reading the sensor can give: the text is the exact conversion rounded as announced, and fits in
 * 4 characters (temperature) and 5 (pressure, inHg), the widths the layout was checked with. */
static void test_imperial_sweep(void)
{
    int bad = 0, count = 0;
    for (int i = -4000; i <= 8500; i++)                         /* every 0.01 C of the plausible range */
    {
        float c = (float)i / 100.0f;
        climate_view_t v = imp(c, 50, 1013);
        double f = (double)c * 1.8 + 32.0;
        double got = atof(v.temperature);
        double tol = (strchr(v.temperature, '.') != NULL) ? 0.0501 : 0.5001;
        count++;
        if (!v.valid || fabs(got - f) > tol || strlen(v.temperature) > 4)
        {
            if (bad++ < 5)
                printf("temperature %.2f C: \"%s\", exact %.4f F\n", c, v.temperature, f);
        }
    }
    for (int p = 300; p <= 1100; p++)
        for (int k = 0; k < 10; k += 3)
        {
            float hpa = (float)p + (float)k / 10.0f;
            if (hpa > 1100.0f)
                continue;
            climate_view_t v = imp(21.5f, 50, hpa);
            double exact = (double)hpa / 33.8638866667;
            count++;
            if (!v.valid || fabs(atof(v.pressure) - exact) > 0.00501 || strlen(v.pressure) > 5 || strlen(v.pressure) < 4)
            {
                if (bad++ < 5)
                    printf("pressure %.1f hPa: \"%s\", exact %.5f inHg\n", hpa, v.pressure, exact);
            }
        }
    CHECK_INT(bad, 0);
    CHECK(count > 12000);
}

int main(void)
{
    test_class();
    test_states();
    test_layout_reference();
    test_layout_bigger_boxes();
    test_top_layout();
    test_parse_units();
    test_metric_unchanged();
    test_time_format();
    test_imperial_values();
    test_imperial_sweep();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
