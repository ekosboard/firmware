/* Host test of battery_display_model.c: the class of a box, the layout tables of the design (SPEC 8.6, "Positions par classe et par
 * variante"), the `show_voltage` setting, and what a reading looks like (glyph thresholds shared with the side bar, texts, inverse
 * video). Pure C: gcc, ASan and UBSan. Exit status 0 = every check passed. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "battery_display_model.h"
#include "side_bar_model.h"

static int g_checks, g_failed;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_STR(a, b) do { const char *x_ = (a), *y_ = (b); g_checks++; if (strcmp(x_, y_) != 0) { g_failed++; \
    printf("FAIL %s:%d: %s is \"%s\", wanted \"%s\"\n", __FILE__, __LINE__, #a, x_, y_); } } while (0)
#define CHECK_INT(a, b) do { long x_ = (long)(a), y_ = (long)(b); g_checks++; if (x_ != y_) { g_failed++; \
    printf("FAIL %s:%d: %s is %ld, wanted %ld\n", __FILE__, __LINE__, #a, x_, y_); } } while (0)

/* ------------------------------------------------------------------ the class of a box */

static void test_class(void)
{
    /* the three reference sizes */
    CHECK(battery_display_class(114, 44) == BATTERY_DISPLAY_MINI);
    CHECK(battery_display_class(150, 100) == BATTERY_DISPLAY_S);
    CHECK(battery_display_class(250, 140) == BATTERY_DISPLAY_M);

    /* the edges: both directions count, with integer comparisons */
    CHECK(battery_display_class(149, 100) == BATTERY_DISPLAY_MINI);
    CHECK(battery_display_class(150, 99) == BATTERY_DISPLAY_MINI);
    CHECK(battery_display_class(249, 140) == BATTERY_DISPLAY_S);
    CHECK(battery_display_class(250, 139) == BATTERY_DISPLAY_S);
    CHECK(battery_display_class(249, 139) == BATTERY_DISPLAY_S);
    CHECK(battery_display_class(800, 99) == BATTERY_DISPLAY_MINI);          /* wide and flat: MINI */
    CHECK(battery_display_class(149, 480) == BATTERY_DISPLAY_MINI);         /* tall and narrow: MINI */
    CHECK(battery_display_class(800, 100) == BATTERY_DISPLAY_S);
    CHECK(battery_display_class(150, 480) == BATTERY_DISPLAY_S);
    CHECK(battery_display_class(800, 480) == BATTERY_DISPLAY_M);
    CHECK(battery_display_class(1, 1) == BATTERY_DISPLAY_MINI);
    CHECK(battery_display_class(0, 0) == BATTERY_DISPLAY_MINI);
}

static void test_show_voltage(void)
{
    CHECK(battery_display_show_voltage(NULL));              /* an instance of a firmware that has no such setting */
    CHECK(battery_display_show_voltage("true"));
    CHECK(!battery_display_show_voltage("false"));
    /* anything but the exact string "false" shows the voltage */
    CHECK(battery_display_show_voltage(""));
    CHECK(battery_display_show_voltage("False"));
    CHECK(battery_display_show_voltage("FALSE"));
    CHECK(battery_display_show_voltage("0"));
    CHECK(battery_display_show_voltage("no"));
    CHECK(battery_display_show_voltage("1"));
    CHECK(battery_display_show_voltage(" false"));
    CHECK(battery_display_show_voltage("false "));
    CHECK(battery_display_show_voltage("falsey"));
}

/* ------------------------------------------------------------------ the layouts */

typedef struct {
    int w, h, frame;
    bool volt;
    battery_display_class_t cls;
    int icon_px, pct_px, icon_x, icon_y, pct_x, pct_y;
    bool has_volt;
    int volt_px, volt_x, volt_y;
    bool has_rule;
    int rule_x, rule_y, rule_w, rule_h;
} want_t;

static void check_layout(const want_t *x, const char *what)
{
    battery_display_layout_t l;

    battery_display_layout(x->w, x->h, x->frame, x->volt, &l);
    int before = g_failed;
    CHECK_INT(l.cls, x->cls);
    CHECK_INT(l.icon_px, x->icon_px);
    CHECK_INT(l.pct_px, x->pct_px);
    CHECK_INT(l.icon_x, x->icon_x);
    CHECK_INT(l.icon_y, x->icon_y);
    CHECK_INT(l.pct_x, x->pct_x);
    CHECK_INT(l.pct_y, x->pct_y);
    CHECK_INT(l.has_volt, x->has_volt);
    CHECK_INT(l.volt_px, x->volt_px);
    CHECK_INT(l.volt_x, x->volt_x);
    CHECK_INT(l.volt_y, x->volt_y);
    CHECK_INT(l.has_rule, x->has_rule);
    CHECK_INT(l.rule_x, x->rule_x);
    CHECK_INT(l.rule_y, x->rule_y);
    CHECK_INT(l.rule_w, x->rule_w);
    CHECK_INT(l.rule_h, x->rule_h);
    if (g_failed != before)
        printf("  (layout: %s)\n", what);
}

static void test_layouts(void)
{
    /* the table of the SPEC, one line per variant. frame 4: the box has its frame (every reference size does). */
    const want_t table[] = {
        /* MINI: icon 24 at (10, 8), Bold 24 at (41, 5), no voltage whatever the setting says */
        { 114, 44, 4, true,  BATTERY_DISPLAY_MINI, 24, 24, 10, 8, 41, 5, false, 0, 0, 0, false, 0, 0, 0, 0 },
        { 114, 44, 4, false, BATTERY_DISPLAY_MINI, 24, 24, 10, 8, 41, 5, false, 0, 0, 0, false, 0, 0, 0, 0 },
        /* S with the voltage: (16, 18), (56, 15), voltage Regular 22 at (15, 52) */
        { 150, 100, 4, true,  BATTERY_DISPLAY_S, 32, 32, 16, 18, 56, 15, true, 22, 15, 52, false, 0, 0, 0, 0 },
        /* S without: one row centred vertically in the 96 px of the box minus its frame: (96 - 37) / 2 = 29 */
        { 150, 100, 4, false, BATTERY_DISPLAY_S, 32, 32, 16, 32, 56, 29, false, 0, 0, 0, false, 0, 0, 0, 0 },
        /* M with: (16, 15), (77, 1), the rule at (16, 82) 218 x 2, voltage Regular 24 at (15, 96) */
        { 250, 140, 4, true,  BATTERY_DISPLAY_M, 48, 64, 16, 15, 77, 1, true, 24, 15, 96, true, 16, 82, 218, 2 },
        /* M without: (136 - 76) / 2 = 30, no rule */
        { 250, 140, 4, false, BATTERY_DISPLAY_M, 48, 64, 16, 44, 77, 30, false, 0, 0, 0, false, 0, 0, 0, 0 },
    };

    for (size_t i = 0; i < sizeof(table) / sizeof(table[0]); i++)
    {
        char what[64];
        snprintf(what, sizeof(what), "%dx%d volt=%d", table[i].w, table[i].h, table[i].volt);
        check_layout(&table[i], what);
    }

    /* A bigger box keeps the anchors of the class: only the rule follows the width, and the row without a voltage follows the height */
    {
        want_t s_wide = { 300, 100, 4, true, BATTERY_DISPLAY_S, 32, 32, 16, 18, 56, 15, true, 22, 15, 52, false, 0, 0, 0, 0 };
        check_layout(&s_wide, "S, 300 wide: the anchors do not move");
        want_t s_tall_nov = { 200, 200, 4, false, BATTERY_DISPLAY_S, 32, 32, 16, 82, 56, 79, false, 0, 0, 0, false, 0, 0, 0, 0 };
        check_layout(&s_tall_nov, "S, 200 high without a voltage: centred on (200 - 4 - 37) / 2 = 79");
    }
}

static void test_layout_more(void)
{
    battery_display_layout_t l;

    /* the rule stretches to 16 px from the right edge, whatever the width */
    battery_display_layout(250, 140, 4, true, &l);
    CHECK_INT(l.rule_x + l.rule_w, 250 - 16);
    battery_display_layout(400, 200, 4, true, &l);
    CHECK_INT(l.cls, BATTERY_DISPLAY_M);
    CHECK_INT(l.rule_x, 16);
    CHECK_INT(l.rule_w, 368);
    CHECK_INT(l.rule_x + l.rule_w, 400 - 16);
    CHECK_INT(l.pct_y, 1);                                  /* with the voltage everything is anchored at the top */

    /* a box with no frame (480 x 320 and more) centres on its whole height */
    battery_display_layout(480, 320, 0, false, &l);
    CHECK_INT(l.cls, BATTERY_DISPLAY_M);
    CHECK_INT(l.pct_y, (320 - BATTERY_DISPLAY_M_PCT_H) / 2);
    CHECK_INT(l.icon_y, l.pct_y + 14);
    battery_display_layout(480, 320, 4, false, &l);
    CHECK_INT(l.pct_y, (320 - 4 - BATTERY_DISPLAY_M_PCT_H) / 2);

    /* MINI ignores the height and the setting, in a box taller than its reference */
    battery_display_layout(120, 90, 4, false, &l);
    CHECK_INT(l.cls, BATTERY_DISPLAY_MINI);
    CHECK_INT(l.pct_y, 5);
    CHECK_INT(l.icon_y, 8);
    CHECK(!l.has_volt);
    CHECK(!l.has_rule);

    /* never a negative position, even for a box shorter than the row (the row is cut, not moved out of the box) */
    battery_display_layout(250, 140, 400, false, &l);
    CHECK(l.pct_y >= 0 && l.icon_y >= 0);

    /* the ink of every element stays inside the usable box for the reference sizes: the percentage at 100 % ends at
     * 132 (S) and 233 (M) of the design, the right edge of the content area is w - 4 */
    battery_display_layout(150, 100, 4, true, &l);
    CHECK(l.pct_x + (132 - 56) < 150 - 4);
    battery_display_layout(250, 140, 4, true, &l);
    CHECK(l.pct_x + (233 - 77) < 250 - 4);

    /* the line heights the layout is made for are the ones of the three fonts of the design: the harness checks them against the fonts */
    CHECK_INT(BATTERY_DISPLAY_MINI_PCT_H, 28);
    CHECK_INT(BATTERY_DISPLAY_S_PCT_H, 37);
    CHECK_INT(BATTERY_DISPLAY_M_PCT_H, 76);
}

/* ------------------------------------------------------------------ what a reading looks like */

static void view_ok(float pct, float volt, uint32_t glyph, bool inverted, const char *pct_text, const char *volt_text)
{
    battery_display_view_t v;

    battery_display_view(BATTERY_DISPLAY_READING_OK, pct, true, volt, &v);
    int before = g_failed;
    CHECK_INT(v.glyph, glyph);
    CHECK_INT(v.inverted, inverted);
    CHECK_STR(v.pct, pct_text);
    CHECK_STR(v.volt, volt_text);
    if (g_failed != before)
        printf("  (reading %.2f %% %.3f V)\n", (double)pct, (double)volt);
}

static void test_view(void)
{
    /* the thresholds of the side bar: >= 70 full, >= 35 half, >= 15 quarter, below empty and inverted, on the ROUNDED value */
    view_ok(100.0f, 4.20f, 0xF240, false, "100%", "4.20V");
    view_ok(86.0f, 4.03f, 0xF240, false, "86%", "4.03V");
    view_ok(70.0f, 3.90f, 0xF240, false, "70%", "3.90V");
    view_ok(69.6f, 3.90f, 0xF240, false, "70%", "3.90V");           /* what is written decides */
    view_ok(69.4f, 3.90f, 0xF242, false, "69%", "3.90V");
    view_ok(35.0f, 3.70f, 0xF242, false, "35%", "3.70V");
    view_ok(34.6f, 3.70f, 0xF242, false, "35%", "3.70V");
    view_ok(34.4f, 3.70f, 0xF243, false, "34%", "3.70V");
    view_ok(15.0f, 3.50f, 0xF243, false, "15%", "3.50V");
    view_ok(14.6f, 3.50f, 0xF243, false, "15%", "3.50V");           /* 14.6 reads 15 %: not low */
    view_ok(14.4f, 3.50f, 0xF244, true, "14%", "3.50V");
    view_ok(12.0f, 3.14f, 0xF244, true, "12%", "3.14V");
    view_ok(8.0f, 3.30f, 0xF244, true, "8%", "3.30V");
    view_ok(0.0f, 3.00f, 0xF244, true, "0%", "3.00V");
    /* out of range is brought back */
    view_ok(120.0f, 4.20f, 0xF240, false, "100%", "4.20V");
    view_ok(-5.0f, 3.00f, 0xF244, true, "0%", "3.00V");

    /* the glyphs and thresholds ARE the ones of the side bar: for every tenth of a point the two agree */
    for (int tenth = -20; tenth <= 1200; tenth++)
    {
        float pct = (float)tenth / 10.0f;
        side_bar_battery_t sb;
        battery_display_view_t v;

        side_bar_battery_state(true, pct, &sb);
        battery_display_view(BATTERY_DISPLAY_READING_OK, pct, true, 4.0f, &v);
        CHECK(v.glyph == sb.glyph && v.inverted == sb.inverted && strcmp(v.pct, sb.text) == 0);
    }

    /* no reading: the empty battery, "--%" and "--V", NOT inverted (an unknown level is not an alarm) */
    {
        battery_display_view_t v;

        battery_display_view(BATTERY_DISPLAY_READING_NONE, 0.0f, false, 0.0f, &v);
        CHECK_INT(v.glyph, 0xF244);
        CHECK(!v.inverted);
        CHECK_STR(v.pct, "--%");
        CHECK_STR(v.volt, "--V");

        /* the arguments of a reading that does not exist are not looked at */
        battery_display_view(BATTERY_DISPLAY_READING_NONE, 80.0f, true, 4.0f, &v);
        CHECK_INT(v.glyph, 0xF244);
        CHECK(!v.inverted);
        CHECK_STR(v.pct, "--%");
        CHECK_STR(v.volt, "--V");
    }

    /* error of the provider: "ERR" and "--V", empty battery, not inverted */
    {
        battery_display_view_t v;

        battery_display_view(BATTERY_DISPLAY_READING_ERROR, 80.0f, true, 4.0f, &v);
        CHECK_INT(v.glyph, 0xF244);
        CHECK(!v.inverted);
        CHECK_STR(v.pct, "ERR");
        CHECK_STR(v.volt, "--V");
    }

    /* a percentage that is not a number is no measurement: the "no reading" look, never a made-up value */
    {
        battery_display_view_t v;

        battery_display_view(BATTERY_DISPLAY_READING_OK, NAN, true, 3.9f, &v);
        CHECK_INT(v.glyph, 0xF244);
        CHECK(!v.inverted);
        CHECK_STR(v.pct, "--%");
        CHECK_STR(v.volt, "3.90V");
    }

    /* the voltage: two decimals, "--V" when missing or not plausible */
    {
        battery_display_view_t v;

        battery_display_view(BATTERY_DISPLAY_READING_OK, 50.0f, false, 4.0f, &v);
        CHECK_STR(v.volt, "--V");
        battery_display_view(BATTERY_DISPLAY_READING_OK, 50.0f, true, NAN, &v);
        CHECK_STR(v.volt, "--V");
        battery_display_view(BATTERY_DISPLAY_READING_OK, 50.0f, true, INFINITY, &v);
        CHECK_STR(v.volt, "--V");
        battery_display_view(BATTERY_DISPLAY_READING_OK, 50.0f, true, -1.0f, &v);
        CHECK_STR(v.volt, "--V");
        battery_display_view(BATTERY_DISPLAY_READING_OK, 50.0f, true, 1000.0f, &v);
        CHECK_STR(v.volt, "--V");
        battery_display_view(BATTERY_DISPLAY_READING_OK, 50.0f, true, 4.2049f, &v);
        CHECK_STR(v.volt, "4.20V");
        battery_display_view(BATTERY_DISPLAY_READING_OK, 50.0f, true, 0.0f, &v);
        CHECK_STR(v.volt, "0.00V");
        battery_display_view(BATTERY_DISPLAY_READING_OK, 50.0f, true, 12.345f, &v);
        CHECK(strlen(v.volt) < sizeof(v.volt));
    }

    /* the texts fit their buffers whatever the reading */
    {
        battery_display_view_t v;

        battery_display_view(BATTERY_DISPLAY_READING_OK, 1e30f, true, 99.99f, &v);
        CHECK_STR(v.pct, "100%");
        CHECK_STR(v.volt, "99.99V");
        battery_display_view(BATTERY_DISPLAY_READING_OK, -1e30f, true, 0.0f, &v);
        CHECK_STR(v.pct, "0%");
    }
}

int main(void)
{
    test_class();
    test_show_voltage();
    test_layouts();
    test_layout_more();
    test_view();
    printf("battery_display_model: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
