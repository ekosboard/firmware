/* Host test of side_bar_model.c: the geometry and the choices of the side bar, against the numbers of the design
 * (design/SPEC.md 4.1 to 4.5, round3/elements.json). Exit status 0 = every check passed. */
#include "side_bar_model.h"
#include "time_format.h"
#include "icons.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int g_fail;
static int g_checks;

#define CHECK(cond) do { g_checks++; if (!(cond)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_STR(got, want) do { g_checks++; const char *g_ = (got), *w_ = (want); \
    if (strcmp(g_, w_) != 0) { g_fail++; printf("FAIL %s:%d: %s = \"%s\", want \"%s\"\n", __FILE__, __LINE__, #got, g_, w_); } } while (0)
#define CHECK_INT(got, want) do { g_checks++; long g_ = (long)(got), w_ = (long)(want); \
    if (g_ != w_) { g_fail++; printf("FAIL %s:%d: %s = %ld, want %ld\n", __FILE__, __LINE__, #got, g_, w_); } } while (0)

/* ───── zones ───── */

static void test_zones(void)
{
    /* three zones, the whole height, y and h multiples of 8 */
    CHECK_INT(SIDE_BAR_STATUS_H + SIDE_BAR_NAV_H + SIDE_BAR_LAST_H, SIDE_BAR_HEIGHT);
    CHECK_INT(SIDE_BAR_STATUS_Y + SIDE_BAR_STATUS_H, SIDE_BAR_NAV_Y);
    CHECK_INT(SIDE_BAR_NAV_Y + SIDE_BAR_NAV_H, SIDE_BAR_LAST_Y);
    CHECK_INT(SIDE_BAR_LAST_Y + SIDE_BAR_LAST_H, SIDE_BAR_HEIGHT);
    CHECK_INT(SIDE_BAR_STATUS_Y % 8 + SIDE_BAR_STATUS_H % 8 + SIDE_BAR_NAV_Y % 8 + SIDE_BAR_NAV_H % 8 +
              SIDE_BAR_LAST_Y % 8 + SIDE_BAR_LAST_H % 8, 0);
    CHECK_INT(SIDE_BAR_X + SIDE_BAR_WIDTH, 800);
    CHECK_INT(SIDE_BAR_X % 8, 0);                       /* a partial refresh starts on a byte */
    CHECK_INT(SIDE_BAR_X + SIDE_BAR_CENTER_X, 761);     /* centre of the useful column */
}

/* ───── navigation geometry (SPEC 4.2, 4.3, 4.4) ───── */

static void test_layout_three(void)
{
    side_bar_nav_t nav;
    side_bar_nav_layout(3, &nav);

    CHECK(nav.show);
    CHECK_INT(nav.n, 3);
    /* sb_box_1 at (737, 161) 48x48, sb_box_2 (737, 217), sb_box_3 (737, 273): centres 185, 241, 297 */
    CHECK_INT(nav.box_cy[0], 161 + 24);
    CHECK_INT(nav.box_cy[1], 217 + 24);
    CHECK_INT(nav.box_cy[2], 273 + 24);
    /* arrows at y = 142 and 340 (SPEC 4.2) */
    CHECK_INT(nav.up_cy, 142);
    CHECK_INT(nav.down_cy, 340);
    /* box x: 737 - 720 = 17, i.e. centred on SIDE_BAR_CENTER_X */
    CHECK_INT(SIDE_BAR_CENTER_X - SIDE_BAR_BOX / 2, 737 - 720);
}

static void test_layout_two(void)
{
    side_bar_nav_t nav;
    side_bar_nav_layout(2, &nav);

    CHECK(nav.show);
    CHECK_INT(nav.n, 2);
    /* "Deux écrans": sb_box_2 at (737, 245) 48x48 is the second box, centre 269; the first is 213 */
    CHECK_INT(nav.box_cy[0], 213);
    CHECK_INT(nav.box_cy[1], 245 + 24);
    /* arrows at y = 170 and 312 (SPEC 4.2) */
    CHECK_INT(nav.up_cy, 170);
    CHECK_INT(nav.down_cy, 312);
}

static void test_layout_none(void)
{
    side_bar_nav_t nav;

    /* one screen, none, a nonsense count: no navigation */
    for (int n = -1; n <= 1; n++)
    {
        memset(&nav, 0xAA, sizeof(nav));
        side_bar_nav_layout(n, &nav);
        CHECK(!nav.show);
        CHECK_INT(nav.n, 0);
    }

    /* more than three is cut to three */
    side_bar_nav_layout(7, &nav);
    CHECK(nav.show);
    CHECK_INT(nav.n, 3);
}

static void test_layout_stays_in_the_nav_zone(void)
{
    for (int n = 2; n <= 3; n++)
    {
        side_bar_nav_t nav;
        side_bar_nav_layout(n, &nav);

        /* the boxes and the touch zones are inside the NAV zone (96 to 384), every touch zone is the width of the bar */
        CHECK(nav.tap_up.y >= SIDE_BAR_NAV_Y);
        CHECK(nav.tap_down.y + nav.tap_down.h <= SIDE_BAR_NAV_Y + SIDE_BAR_NAV_H);
        for (int i = 0; i < n; i++)
        {
            CHECK(nav.box_cy[i] - SIDE_BAR_BOX / 2 >= SIDE_BAR_NAV_Y);
            CHECK(nav.box_cy[i] + SIDE_BAR_BOX / 2 <= SIDE_BAR_NAV_Y + SIDE_BAR_NAV_H);
            CHECK_INT(nav.tap_case[i].w, SIDE_BAR_WIDTH);
            CHECK_INT(nav.tap_case[i].h, 56);
            CHECK_INT(nav.tap_case[i].x, 0);
            /* the touch zone is centred on its box */
            CHECK_INT(nav.tap_case[i].y + nav.tap_case[i].h / 2, nav.box_cy[i]);
        }
        CHECK_INT(nav.tap_up.h, 48);
        CHECK_INT(nav.tap_down.h, 48);
        CHECK_INT(nav.tap_up.w, SIDE_BAR_WIDTH);
        CHECK_INT(nav.tap_up.y + nav.tap_up.h / 2, nav.up_cy);
        CHECK_INT(nav.tap_down.y + nav.tap_down.h / 2, nav.down_cy);
    }
}

static void test_layout_symmetry(void)
{
    /* the column is centred on y = 241 whatever n */
    for (int n = 2; n <= 3; n++)
    {
        side_bar_nav_t nav;
        side_bar_nav_layout(n, &nav);
        CHECK_INT(nav.up_cy + nav.down_cy, 2 * SIDE_BAR_BOX_MID_Y);
        CHECK_INT(nav.box_cy[0] + nav.box_cy[n - 1], 2 * SIDE_BAR_BOX_MID_Y);
        for (int i = 1; i < n; i++)
            CHECK_INT(nav.box_cy[i] - nav.box_cy[i - 1], SIDE_BAR_BOX_PITCH);
    }
}

/* The arrows' zones (48 high) reach 9 px into the neighbouring box's zone (56 high): the SPEC's sizes, which
 * overlap. The drawing creates the zones of the boxes after those of the arrows, so a tap in the 9 px goes to the box. */
static void test_tap_zones_overlap_is_nine_pixels(void)
{
    side_bar_nav_t nav;
    side_bar_nav_layout(3, &nav);

    int up_bottom = nav.tap_up.y + nav.tap_up.h;
    CHECK_INT(up_bottom - nav.tap_case[0].y, 9);
    int down_top = nav.tap_down.y;
    CHECK_INT(nav.tap_case[2].y + nav.tap_case[2].h - down_top, 9);
    /* the boxes do not overlap each other */
    CHECK_INT(nav.tap_case[1].y, nav.tap_case[0].y + nav.tap_case[0].h);
}

/* ───── which screens ───── */

static void test_collect(void)
{
    uint8_t s[SIDE_BAR_MAX_SCREENS];

    bool all[3] = { true, true, true };
    CHECK_INT(side_bar_nav_collect(all, 3, s, 3), 3);
    CHECK_INT(s[0], 0);
    CHECK_INT(s[1], 1);
    CHECK_INT(s[2], 2);

    bool gap[3] = { true, false, true };
    CHECK_INT(side_bar_nav_collect(gap, 3, s, 3), 2);
    CHECK_INT(s[0], 0);
    CHECK_INT(s[1], 2);

    bool none[3] = { false, false, false };
    CHECK_INT(side_bar_nav_collect(none, 3, s, 3), 0);

    bool only_last[3] = { false, false, true };
    CHECK_INT(side_bar_nav_collect(only_last, 3, s, 3), 1);
    CHECK_INT(s[0], 2);

    /* the cap: more configured screens than the bar has boxes */
    bool five[5] = { true, true, true, true, true };
    CHECK_INT(side_bar_nav_collect(five, 5, s, 3), 3);
    CHECK_INT(s[2], 2);

    CHECK_INT(side_bar_nav_collect(NULL, 3, s, 3), 0);
    CHECK_INT(side_bar_nav_collect(all, 3, NULL, 3), 0);
    CHECK_INT(side_bar_nav_collect(all, 0, s, 3), 0);
}

static void test_rank(void)
{
    uint8_t s[2] = { 0, 2 };
    CHECK_INT(side_bar_nav_rank(s, 2, 0), 0);
    CHECK_INT(side_bar_nav_rank(s, 2, 2), 1);
    CHECK_INT(side_bar_nav_rank(s, 2, 1), -1);
    CHECK_INT(side_bar_nav_rank(s, 0, 0), -1);
}

/* ───── what a tap does ───── */

static void test_tap_boxes(void)
{
    uint8_t three[3] = { 0, 1, 2 };

    CHECK_INT(side_bar_tap_target(three, 3, 0, 1), 1);      /* box 2 from screen 0 */
    CHECK_INT(side_bar_tap_target(three, 3, 0, 2), 2);
    CHECK_INT(side_bar_tap_target(three, 3, 1, 0), 0);
    CHECK_INT(side_bar_tap_target(three, 3, 1, 1), -1);     /* the box of the screen that is shown: nothing */
    CHECK_INT(side_bar_tap_target(three, 3, 0, 3), -1);     /* a box that does not exist */

    /* a gap: the box leads to the screen of that rank, not to the screen of that number */
    uint8_t gap[2] = { 0, 2 };
    CHECK_INT(side_bar_tap_target(gap, 2, 0, 1), 2);
    CHECK_INT(side_bar_tap_target(gap, 2, 2, 0), 0);
    CHECK_INT(side_bar_tap_target(gap, 2, 2, 2), -1);
}

static void test_tap_arrows(void)
{
    uint8_t three[3] = { 0, 1, 2 };

    CHECK_INT(side_bar_tap_target(three, 3, 0, SIDE_BAR_TAP_NEXT), 1);
    CHECK_INT(side_bar_tap_target(three, 3, 1, SIDE_BAR_TAP_NEXT), 2);
    CHECK_INT(side_bar_tap_target(three, 3, 2, SIDE_BAR_TAP_NEXT), 0);      /* 3 -> 1 */
    CHECK_INT(side_bar_tap_target(three, 3, 0, SIDE_BAR_TAP_PREV), 2);      /* 1 -> 3 */
    CHECK_INT(side_bar_tap_target(three, 3, 2, SIDE_BAR_TAP_PREV), 1);

    uint8_t gap[2] = { 0, 2 };
    CHECK_INT(side_bar_tap_target(gap, 2, 0, SIDE_BAR_TAP_NEXT), 2);
    CHECK_INT(side_bar_tap_target(gap, 2, 2, SIDE_BAR_TAP_NEXT), 0);
    CHECK_INT(side_bar_tap_target(gap, 2, 2, SIDE_BAR_TAP_PREV), 0);

    /* the screen is not in the list (the bar sits on a screen that was emptied): no guess */
    CHECK_INT(side_bar_tap_target(gap, 2, 1, SIDE_BAR_TAP_NEXT), -1);
}

static void test_tap_without_navigation(void)
{
    uint8_t one[1] = { 1 };
    CHECK_INT(side_bar_tap_target(one, 1, 1, 0), -1);
    CHECK_INT(side_bar_tap_target(one, 1, 1, SIDE_BAR_TAP_NEXT), -1);
    CHECK_INT(side_bar_tap_target(one, 0, 1, SIDE_BAR_TAP_NEXT), -1);
    CHECK_INT(side_bar_tap_target(NULL, 3, 0, 1), -1);
}

/* The ink of a digit is centred the way the design does it: its left edge is the centre minus half its width. The
 * widths are the ones measured in the images of the design (Roboto 28: "2" 13 px, "1" 8 px; bold "1" 9, bold "2" 14). */
static void test_ink_left(void)
{
    CHECK_INT(side_bar_ink_left(41, 13), 35);
    CHECK_INT(side_bar_ink_left(41, 8), 37);
    CHECK_INT(side_bar_ink_left(41, 9), 37);
    CHECK_INT(side_bar_ink_left(41, 14), 34);
    CHECK_INT(side_bar_ink_left(41, 0), 41);
}

/* ───── STATUS: the battery (SPEC 4.2, 4.3, 4.4) ───── */

static side_bar_battery_t battery(float pct)
{
    side_bar_battery_t b;
    side_bar_battery_state(true, pct, &b);
    return b;
}

static void test_battery_glyph_thresholds(void)
{
    /* >= 70 full, >= 35 half, >= 15 quarter, else empty; the rounded value decides */
    CHECK_INT(battery(100).glyph, 0xF240);
    CHECK_INT(battery(86).glyph, 0xF240);
    CHECK_INT(battery(70).glyph, 0xF240);
    CHECK_INT(battery(69.6f).glyph, 0xF240);        /* reads 70% */
    CHECK_INT(battery(69.4f).glyph, 0xF242);        /* reads 69% */
    CHECK_INT(battery(52).glyph, 0xF242);
    CHECK_INT(battery(35).glyph, 0xF242);
    CHECK_INT(battery(34.6f).glyph, 0xF242);        /* reads 35% */
    CHECK_INT(battery(34.4f).glyph, 0xF243);        /* reads 34% */
    CHECK_INT(battery(23).glyph, 0xF243);
    CHECK_INT(battery(15).glyph, 0xF243);
    CHECK_INT(battery(14.6f).glyph, 0xF243);        /* reads 15% */
    CHECK_INT(battery(14.4f).glyph, 0xF244);        /* reads 14% */
    CHECK_INT(battery(12).glyph, 0xF244);
    CHECK_INT(battery(0).glyph, 0xF244);
}

static void test_battery_inverted_below_fifteen(void)
{
    CHECK(!battery(100).inverted);
    CHECK(!battery(23).inverted);
    CHECK(!battery(15).inverted);
    CHECK(!battery(14.6f).inverted);                /* reads 15%: not inverted */
    CHECK(battery(14.4f).inverted);
    CHECK(battery(12).inverted);
    CHECK(battery(0).inverted);
}

static void test_battery_text(void)
{
    CHECK_STR(battery(86).text, "86%");
    CHECK_STR(battery(86.4f).text, "86%");
    CHECK_STR(battery(86.5f).text, "87%");
    CHECK_STR(battery(100).text, "100%");
    CHECK_STR(battery(0).text, "0%");
    CHECK_STR(battery(7).text, "7%");
    CHECK_INT(battery(86.4f).pct, 86);
    CHECK(battery(86).known);
}

static void test_battery_out_of_range(void)
{
    CHECK_STR(battery(100.4f).text, "100%");
    CHECK_STR(battery(250).text, "100%");
    CHECK_STR(battery(-3).text, "0%");
    CHECK(battery(-3).inverted);
    CHECK_INT(battery(250).glyph, 0xF240);
}

static void test_battery_no_reading(void)
{
    side_bar_battery_t b;

    /* no reading: "--%", the empty glyph, never inverted, never a made-up number */
    side_bar_battery_state(false, 86, &b);
    CHECK(!b.known);
    CHECK_STR(b.text, "--%");
    CHECK_INT(b.pct, -1);
    CHECK_INT(b.glyph, 0xF244);
    CHECK(!b.inverted);

    side_bar_battery_state(true, NAN, &b);
    CHECK(!b.known);
    CHECK_STR(b.text, "--%");
    CHECK(!b.inverted);
}

static void test_battery_layout(void)
{
    int icon, text;

    /* "86%" is 30 px wide: glyph at 733, text at 760 on the screen (sb_bat_icon, sb_bat_pct) */
    side_bar_battery_layout(30, &icon, &text);
    CHECK_INT(icon + SIDE_BAR_X, 733);
    CHECK_INT(text + SIDE_BAR_X, 760);
    /* "100%" is 39 px wide: 728 and 755, the group fills x 728 to 794 */
    side_bar_battery_layout(39, &icon, &text);
    CHECK_INT(icon + SIDE_BAR_X, 728);
    CHECK_INT(text + SIDE_BAR_X, 755);
    CHECK_INT(icon + SIDE_BAR_BAT_ICON_W + SIDE_BAR_BAT_GAP + 39 + SIDE_BAR_X, 794);
    /* the group stays in the useful column (x 2 to 80, so a text up to 51 px) whatever the text */
    for (int w = 0; w <= 51; w++)
    {
        side_bar_battery_layout(w, &icon, &text);
        CHECK(icon >= SIDE_BAR_RULE_W);
        CHECK(text + w <= SIDE_BAR_WIDTH);
    }
    /* the inverted cell (below 15 %, so a text of one or two digits: at most 30 px, "86%" is 30) holds the group */
    side_bar_battery_layout(30, &icon, &text);
    CHECK(icon >= SIDE_BAR_BAT_CELL_X);
    CHECK(text + 30 <= SIDE_BAR_BAT_CELL_X + SIDE_BAR_BAT_CELL_W);
}

static void test_utf8(void)
{
    char s[5];

    /* the glyphs of the battery, against the icon table of the firmware */
    CHECK_INT(side_bar_utf8(SIDE_BAR_GLYPH_BAT_FULL, s), 3);
    CHECK_STR(s, ICON_BATTERY_BATTERY_FULL);
    side_bar_utf8(SIDE_BAR_GLYPH_BAT_HALF, s);
    CHECK_STR(s, ICON_BATTERY_BATTERY_HALF);
    side_bar_utf8(SIDE_BAR_GLYPH_BAT_QUARTER, s);
    CHECK_STR(s, ICON_BATTERY_BATTERY_QUARTER);
    side_bar_utf8(SIDE_BAR_GLYPH_BAT_EMPTY, s);
    CHECK_STR(s, ICON_BATTERY_BATTERY_EMPTY);
    /* a code point above the BMP: U+F0450 is the refresh icon */
    CHECK_INT(side_bar_utf8(0xF0450, s), 4);
    CHECK_STR(s, ICON_SYSTEM_REFRESH);
    /* the ends and what is not a character */
    CHECK_INT(side_bar_utf8('A', s), 1);
    CHECK_STR(s, "A");
    CHECK_INT(side_bar_utf8(0xE9, s), 2);
    CHECK_INT(side_bar_utf8(0xD800, s), 0);
    CHECK_INT(side_bar_utf8(0x110000, s), 0);
}

/* ───── LAST: the last refresh (SPEC 4.2, 4.3, 4.4) ───── */

static side_bar_last_t last_at(int mday, int mon, int hour, int min)
{
    struct tm tm = { .tm_mday = mday, .tm_mon = mon, .tm_hour = hour, .tm_min = min };
    side_bar_last_t l;
    side_bar_last_state(true, &tm, TIME_FORMAT_24H, &l);
    return l;
}

static void test_last_text(void)
{
    /* the references of the design: 14:32 and 9 NOV, then 08:05 and 10 NOV */
    side_bar_last_t l = last_at(9, 10, 14, 32);
    CHECK(l.valid);
    CHECK_STR(l.time, "14:32");
    CHECK_STR(l.date, "9 NOV");
    l = last_at(10, 10, 8, 5);
    CHECK_STR(l.time, "08:05");
    CHECK_STR(l.date, "10 NOV");
    /* midnight and the end of the day: 24 h, two digits, no leading zero on the day */
    CHECK_STR(last_at(1, 0, 0, 0).time, "00:00");
    CHECK_STR(last_at(1, 0, 0, 0).date, "1 JAN");
    CHECK_STR(last_at(31, 11, 23, 59).time, "23:59");
    CHECK_STR(last_at(31, 11, 23, 59).date, "31 DEC");
}

static side_bar_last_t last_at12(int hour, int min)
{
    struct tm tm = { .tm_mday = 9, .tm_mon = 10, .tm_hour = hour, .tm_min = min };
    side_bar_last_t l;
    side_bar_last_state(true, &tm, TIME_FORMAT_12H, &l);
    return l;
}

/* 12 h: the compact form ("2:32p"), because the bar is 80 px wide: the icon, "12:32 PM" and the gaps would not fit */
static void test_last_12h(void)
{
    CHECK_STR(last_at12(0, 0).time, "12:00a");
    CHECK_STR(last_at12(12, 0).time, "12:00p");
    CHECK_STR(last_at12(9, 5).time, "9:05a");
    CHECK_STR(last_at12(23, 59).time, "11:59p");
    CHECK_STR(last_at12(14, 32).time, "2:32p");
    CHECK(last_at12(14, 32).valid);
    CHECK_STR(last_at12(14, 32).date, "9 NOV");       /* the date does not depend on the format */
    side_bar_last_t l = last_at12(10, 28);
    CHECK(strlen(l.time) <= 6);         /* the width in px is checked by the render (render-time) */
    CHECK_INT(strlen(last_at12(0, 0).time), 6);
    /* no time in 12 h either */
    struct tm tm = { .tm_mday = 9, .tm_mon = 10, .tm_hour = 14, .tm_min = 32 };
    side_bar_last_state(false, &tm, TIME_FORMAT_12H, &l);
    CHECK(!l.valid);
    CHECK_STR(l.time, "--:--");
    CHECK_STR(l.date, "--");
}

static void test_last_months(void)
{
    static const char *const want[12] = { "1 JAN", "1 FEB", "1 MAR", "1 APR", "1 MAY", "1 JUN", "1 JUL", "1 AUG",
        "1 SEP", "1 OCT", "1 NOV", "1 DEC" };

    for (int m = 0; m < 12; m++)
        CHECK_STR(last_at(1, m, 12, 0).date, want[m]);
}

static void test_last_no_time(void)
{
    struct tm tm = { .tm_mday = 9, .tm_mon = 10, .tm_hour = 14, .tm_min = 32 };
    side_bar_last_t l;

    /* no real time: "--:--" and "--", whatever is in the structure */
    side_bar_last_state(false, &tm, TIME_FORMAT_24H, &l);
    CHECK(!l.valid);
    CHECK_STR(l.time, "--:--");
    CHECK_STR(l.date, "--");
    side_bar_last_state(true, NULL, TIME_FORMAT_24H, &l);
    CHECK(!l.valid);
    CHECK_STR(l.time, "--:--");
    /* a structure that is not a date (never filled in, out of range) is no time either */
    tm.tm_mon = 12;
    side_bar_last_state(true, &tm, TIME_FORMAT_24H, &l);
    CHECK(!l.valid);
    tm.tm_mon = 10;
    tm.tm_hour = 24;
    side_bar_last_state(true, &tm, TIME_FORMAT_24H, &l);
    CHECK(!l.valid);
    tm.tm_hour = 14;
    tm.tm_mday = 0;
    side_bar_last_state(true, &tm, TIME_FORMAT_24H, &l);
    CHECK(!l.valid);
}

static void test_last_layout(void)
{
    int icon, time, date;

    /* "14:32" is 40 px wide, "9 NOV" 41: sb_last_icon at 731, sb_last_time at 752, sb_last_date at 740 */
    side_bar_last_layout(40, 41, &icon, &time, &date);
    CHECK_INT(icon + SIDE_BAR_X, 731);
    CHECK_INT(time + SIDE_BAR_X, 752);
    CHECK_INT(date + SIDE_BAR_X, 740);
    /* "10 NOV" is 49 px wide: 736 */
    side_bar_last_layout(40, 49, &icon, &time, &date);
    CHECK_INT(date + SIDE_BAR_X, 736);
    CHECK_INT(icon + SIDE_BAR_X, 731);
    /* the vertical positions of the design (tops of the label boxes) */
    CHECK_INT(SIDE_BAR_LAST_ICON_Y, 427);
    CHECK_INT(SIDE_BAR_LAST_TIME_Y, 425);
    CHECK_INT(SIDE_BAR_LAST_DATE_Y, 450);
    /* inside the useful column (x 2 to 80) whatever the widths: the group of icon and time holds a time up to 56 px */
    for (int w = 0; w <= 56; w++)
    {
        side_bar_last_layout(w, w, &icon, &time, &date);
        CHECK(icon >= SIDE_BAR_RULE_W);
        CHECK(time + w <= SIDE_BAR_WIDTH);
        CHECK(date >= SIDE_BAR_RULE_W);
        CHECK(date + w <= SIDE_BAR_WIDTH);
    }
    CHECK(SIDE_BAR_LAST_ICON_Y >= SIDE_BAR_LAST_Y);
    CHECK(SIDE_BAR_LAST_DATE_Y + 17 <= SIDE_BAR_LAST_Y + SIDE_BAR_LAST_H);
}

/* ───── STATUS: the alert box (SPEC 4.2) ───── */

static void test_alert_choice(void)
{
    /* nothing in normal operation, the gear in config mode, the Wi-Fi alert after a failed synchronisation, and the
     * alert wins over the gear: one icon at a time */
    CHECK_INT(side_bar_alert_choose(false, false), SIDE_BAR_ALERT_NONE);
    CHECK_INT(side_bar_alert_choose(true, false), SIDE_BAR_ALERT_GEAR);
    CHECK_INT(side_bar_alert_choose(false, true), SIDE_BAR_ALERT_WIFI);
    CHECK_INT(side_bar_alert_choose(true, true), SIDE_BAR_ALERT_WIFI);
}

static void test_alert_glyphs(void)
{
    char s[5];

    CHECK_INT(side_bar_alert_glyph(SIDE_BAR_ALERT_NONE), 0);
    CHECK_INT(side_bar_alert_glyph(SIDE_BAR_ALERT_GEAR), 0xF013);
    CHECK_INT(side_bar_alert_glyph(SIDE_BAR_ALERT_WIFI), 0xF16B5);
    /* against the icon table of the firmware: gear U+F013, Wi-Fi alert U+F16B5 */
    side_bar_utf8(side_bar_alert_glyph(SIDE_BAR_ALERT_GEAR), s);
    CHECK_STR(s, ICON_SYSTEM_GEAR);
    side_bar_utf8(side_bar_alert_glyph(SIDE_BAR_ALERT_WIFI), s);
    CHECK_STR(s, ICON_WIFI_WIFI_ALERT);
}

static void test_alert_box_geometry(void)
{
    /* sb_alert at (747, 52), 28 x 28, centred on (761, 66): inside the STATUS zone, under the battery cell */
    CHECK_INT(SIDE_BAR_ALERT_X + SIDE_BAR_X, 747);
    CHECK_INT(SIDE_BAR_ALERT_X + 14, SIDE_BAR_CENTER_X);
    CHECK_INT(SIDE_BAR_ALERT_Y + 14, 66);
    CHECK(SIDE_BAR_ALERT_Y >= SIDE_BAR_BAT_CELL_Y + SIDE_BAR_BAT_CELL_H);
    CHECK(SIDE_BAR_ALERT_Y + 28 <= SIDE_BAR_STATUS_Y + SIDE_BAR_STATUS_H);
}

int main(void)
{
    test_zones();
    test_ink_left();
    test_battery_glyph_thresholds();
    test_battery_inverted_below_fifteen();
    test_battery_text();
    test_battery_out_of_range();
    test_battery_no_reading();
    test_battery_layout();
    test_utf8();
    test_alert_choice();
    test_alert_glyphs();
    test_alert_box_geometry();
    test_last_text();
    test_last_12h();
    test_last_months();
    test_last_no_time();
    test_last_layout();
    test_layout_three();
    test_layout_two();
    test_layout_none();
    test_layout_stays_in_the_nav_zone();
    test_layout_symmetry();
    test_tap_zones_overlap_is_nine_pixels();
    test_collect();
    test_rank();
    test_tap_boxes();
    test_tap_arrows();
    test_tap_without_navigation();

    printf("side_bar_model: %d checks, %d failures\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
