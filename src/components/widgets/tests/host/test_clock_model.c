/* Host test of clock_model.c: the class of a box, the two settings, what the clock says at a moment, and the positions of the layout
 * against the tables of the design of the header (the date first, a rule, then the time) and of the time alone. Pure C: no LVGL.
 * Exit status 0 = every check passed. */
#include <stdio.h>
#include <string.h>
#include "clock_model.h"

static int g_checks, g_failed;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_INT(a, b) do { long x_ = (long)(a), y_ = (long)(b); g_checks++; if (x_ != y_) { g_failed++; \
    printf("FAIL %s:%d: %s is %ld, wanted %ld\n", __FILE__, __LINE__, #a, x_, y_); } } while (0)
#define CHECK_STR(a, b) do { const char *x_ = (a), *y_ = (b); g_checks++; if (strcmp(x_, y_) != 0) { g_failed++; \
    printf("FAIL %s:%d: %s is \"%s\", wanted \"%s\"\n", __FILE__, __LINE__, #a, x_, y_); } } while (0)

static void test_class(void)
{
    CHECK_INT(clock_model_class(200, 120), CLOCK_CLASS_S);
    CHECK_INT(clock_model_class(279, 159), CLOCK_CLASS_S);
    CHECK_INT(clock_model_class(280, 159), CLOCK_CLASS_S);
    CHECK_INT(clock_model_class(279, 400), CLOCK_CLASS_S);
    CHECK_INT(clock_model_class(280, 160), CLOCK_CLASS_M);
    CHECK_INT(clock_model_class(359, 400), CLOCK_CLASS_M);
    CHECK_INT(clock_model_class(400, 239), CLOCK_CLASS_M);
    CHECK_INT(clock_model_class(360, 240), CLOCK_CLASS_L);
    CHECK_INT(clock_model_class(800, 480), CLOCK_CLASS_L);
    CHECK_INT(clock_model_class(1, 1), CLOCK_CLASS_S);
}

static void test_settings(void)
{
    bool block = true;
    CHECK(clock_model_parse_style(NULL, &block) && !block);
    CHECK(clock_model_parse_style("", &block) && !block);
    CHECK(clock_model_parse_style("paper", &block) && !block);
    CHECK(clock_model_parse_style("block", &block) && block);
    CHECK(!clock_model_parse_style("Block", &block) && !block);

    CHECK(clock_model_parse_show_date(NULL));           /* a widget of before the setting */
    CHECK(clock_model_parse_show_date("true"));
    CHECK(!clock_model_parse_show_date("false"));
    CHECK(clock_model_parse_show_date(""));
    CHECK(clock_model_parse_show_date("False"));
    CHECK(clock_model_parse_show_date("0"));
    CHECK(clock_model_parse_show_date("falsey"));
}

static void test_view(void)
{
    struct tm tm = { .tm_year = 126, .tm_mon = 11, .tm_mday = 3, .tm_wday = 4, .tm_hour = 14, .tm_min = 32 };
    clock_view_t v;

    clock_model_build(&v, true, &tm, TIME_FORMAT_24H);
    CHECK(v.valid);
    CHECK_STR(v.time, "14:32");
    CHECK_STR(v.ampm, "");
    CHECK_STR(v.weekday, "Thursday");
    CHECK_STR(v.date_s, "Thu 3 Dec");
    CHECK_STR(v.date_m, "3 Dec");
    CHECK_STR(v.date_l, "3 December 2026");

    clock_model_build(&v, true, &tm, TIME_FORMAT_12H);
    CHECK_STR(v.time, "2:32");
    CHECK_STR(v.ampm, "PM");
    tm.tm_hour = 0;
    tm.tm_min = 0;
    clock_model_build(&v, true, &tm, TIME_FORMAT_12H);
    CHECK_STR(v.time, "12:00");
    CHECK_STR(v.ampm, "AM");

    clock_model_build(&v, false, &tm, TIME_FORMAT_12H);
    CHECK(!v.valid);
    CHECK_STR(v.time, "--:--");
    CHECK_STR(v.ampm, "");
    CHECK_STR(v.weekday, "");
    CHECK_STR(v.date_s, "Time not synced");
    CHECK_STR(v.date_m, "Time not synced");
    CHECK_STR(v.date_l, "Time not synced");
    tm.tm_hour = 24;
    clock_model_build(&v, true, &tm, TIME_FORMAT_24H);
    CHECK(!v.valid);
}

static void check_text(const clock_text_t *t, bool show, int px, bool bold, bool from_right, int x, int y)
{
    CHECK_INT(t->show, show);
    if (!show)
        return;
    CHECK_INT(t->px, px);
    CHECK_INT(t->bold, bold);
    CHECK_INT(t->centred, false);
    CHECK_INT(t->from_right, from_right);
    CHECK_INT(t->x, x);
    CHECK_INT(t->y, y);
}

/* A text centred in width: `x` is its offset from the middle of the box (half of the frame, to the left). */
static void check_mid(const clock_text_t *t, int px, bool bold, int x, int y)
{
    CHECK_INT(t->show, true);
    CHECK_INT(t->px, px);
    CHECK_INT(t->bold, bold);
    CHECK_INT(t->centred, true);
    CHECK_INT(t->from_right, false);
    CHECK_INT(t->x, x);
    CHECK_INT(t->y, y);
}

static void check_rule(const clock_layout_t *l, int y, int w)
{
    CHECK(l->has_rule);
    CHECK_INT(l->rule_x, 16);
    CHECK_INT(l->rule_y, y);
    CHECK_INT(l->rule_w, w - 32);
    CHECK_INT(l->rule_h, 2);
}

/* The date in the header. */
static void test_layout_date(void)
{
    clock_layout_t l;

    clock_model_layout(200, 120, 4, true, true, 0, &l);
    CHECK_INT(l.cls, CLOCK_CLASS_S);
    check_rule(&l, 44, 200);
    check_text(&l.time, true, 64, true, false, 13, 43);
    check_text(&l.weekday, false, 0, false, false, 0, 0);
    check_text(&l.date, true, 22, true, false, 15, 12);
    check_text(&l.ampm, false, 0, false, false, 0, 0);
    clock_model_layout(200, 120, 4, true, true, 33, &l);
    check_text(&l.date, true, 22, true, false, 15, 12);          /* S: the date does not move for AM/PM */
    check_text(&l.ampm, true, 22, true, true, 15, 12);
    clock_model_layout(200, 120, 4, true, false, 0, &l);
    check_text(&l.date, true, 22, false, false, 15, 12);
    check_text(&l.ampm, false, 0, false, false, 0, 0);
    check_rule(&l, 44, 200);

    clock_model_layout(280, 160, 4, true, true, 0, &l);
    CHECK_INT(l.cls, CLOCK_CLASS_M);
    check_rule(&l, 48, 280);
    check_text(&l.time, true, 96, true, false, 12, 46);
    check_text(&l.weekday, true, 24, true, false, 15, 12);
    check_text(&l.date, true, 24, false, true, 15, 12);
    check_text(&l.ampm, false, 0, false, false, 0, 0);
    clock_model_layout(280, 160, 4, true, true, 28, &l);
    check_text(&l.date, true, 24, false, true, 15 + 28 + 8, 12);  /* M: the date leaves the right edge to AM/PM */
    check_text(&l.ampm, true, 18, true, true, 15, 17);
    clock_model_layout(280, 160, 4, true, false, 0, &l);
    check_text(&l.date, true, 24, false, false, 16, 12);
    check_text(&l.weekday, false, 0, false, false, 0, 0);

    clock_model_layout(360, 240, 4, true, true, 0, &l);
    CHECK_INT(l.cls, CLOCK_CLASS_L);
    check_rule(&l, 100, 360);
    check_text(&l.time, true, 128, true, false, 10, 94);
    check_text(&l.weekday, true, 48, true, false, 16, 4);
    check_text(&l.date, true, 24, false, false, 15, 65);
    clock_model_layout(360, 240, 4, true, true, 49, &l);
    check_text(&l.ampm, true, 32, true, true, 16, 20);
    check_text(&l.date, true, 24, false, false, 15, 65);
    clock_model_layout(360, 240, 4, true, false, 0, &l);
    check_text(&l.date, true, 28, false, false, 16, 62);

    /* a bigger box: everything stays where it is, the rule stretches */
    clock_model_layout(480, 320, 0, true, true, 0, &l);
    check_text(&l.time, true, 128, true, false, 10, 94);
    check_rule(&l, 100, 480);
}

/* The time alone, centred in what the frame leaves, in height and in width. */
static void test_layout_nodate(void)
{
    clock_layout_t l;

    clock_model_layout(200, 120, 4, false, true, 0, &l);
    CHECK(!l.has_rule);
    check_text(&l.weekday, false, 0, false, false, 0, 0);
    check_text(&l.date, false, 0, false, false, 0, 0);
    check_text(&l.ampm, false, 0, false, false, 0, 0);
    check_mid(&l.time, 64, true, -2, 20);         /* (116 - 48) / 2 - 14 */
    clock_model_layout(200, 120, 4, false, true, 33, &l);
    check_mid(&l.time, 64, true, -2, 7);
    check_mid(&l.ampm, 22, true, -2, 74);
    check_text(&l.date, false, 0, false, false, 0, 0);
    clock_model_layout(200, 120, 4, false, false, 0, &l);
    check_mid(&l.time, 64, true, -2, 7);
    check_mid(&l.date, 22, false, -2, 74);

    clock_model_layout(280, 160, 4, false, true, 0, &l);
    check_mid(&l.time, 96, true, -2, 21);
    clock_model_layout(280, 160, 4, false, true, 34, &l);
    check_mid(&l.time, 96, true, -2, 6);
    check_mid(&l.ampm, 24, true, -2, 104);
    clock_model_layout(280, 160, 4, false, false, 0, &l);
    check_mid(&l.date, 24, false, -2, 104);

    clock_model_layout(360, 240, 4, false, true, 0, &l);
    check_mid(&l.time, 128, true, -2, 43);
    clock_model_layout(360, 240, 4, false, true, 49, &l);
    check_mid(&l.time, 128, true, -2, 25);
    check_mid(&l.ampm, 32, true, -2, 153);
    clock_model_layout(360, 240, 4, false, false, 0, &l);
    check_mid(&l.time, 128, true, -2, 26);
    check_mid(&l.date, 28, false, -2, 156);

    /* a big box has no frame: (320 - 94) / 2 - 28, and the true middle of the box */
    clock_model_layout(480, 320, 0, false, true, 0, &l);
    check_mid(&l.time, 128, true, 0, 85);
    clock_model_layout(480, 320, 0, false, false, 0, &l);
    check_mid(&l.date, 28, false, 0, 198);                    /* (320 - 128) / 2 + 94 + 14 - 6 */

    /* a box under size.min: never above the top */
    clock_model_layout(200, 40, 4, false, true, 0, &l);
    check_mid(&l.time, 64, true, -2, -14);                     /* the digits at the very top */
    clock_model_layout(20, 120, 4, true, true, 0, &l);
    CHECK_INT(l.rule_w, 0);

    CHECK_INT(clock_model_ampm_px(CLOCK_CLASS_S, true), 22);
    CHECK_INT(clock_model_ampm_px(CLOCK_CLASS_M, true), 18);
    CHECK_INT(clock_model_ampm_px(CLOCK_CLASS_L, true), 32);
    CHECK_INT(clock_model_ampm_px(CLOCK_CLASS_S, false), 22);
    CHECK_INT(clock_model_ampm_px(CLOCK_CLASS_M, false), 24);
    CHECK_INT(clock_model_ampm_px(CLOCK_CLASS_L, false), 32);
}

int main(void)
{
    test_class();
    test_settings();
    test_view();
    test_layout_date();
    test_layout_nodate();
    printf("clock model: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
