/* Host test of climate_model.c: class limits, air band states, band positions (design SPEC 8.2, note of 2026-12-07). */
#include "climate_model.h"
#include <stdio.h>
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

static climate_view_t build(climate_state_t st, float t, float h, float p, air_level_t air, bool gas)
{
    climate_view_t v;
    struct tm tm = { .tm_hour = 14, .tm_min = 5 };
    climate_model_build(&v, st, t, h, p, true, &tm, air, gas);
    return v;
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

int main(void)
{
    test_class();
    test_states();
    test_layout_reference();
    test_layout_bigger_boxes();
    test_top_layout();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
