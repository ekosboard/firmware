/* Host test of side_bar_model.c: the geometry and the choices of the side bar, against the numbers of the design
 * (design/SPEC.md 4.1 to 4.5, round3/elements.json). Exit status 0 = every check passed. */
#include "side_bar_model.h"

#include <stdio.h>
#include <string.h>

static int g_fail;
static int g_checks;

#define CHECK(cond) do { g_checks++; if (!(cond)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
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

int main(void)
{
    test_zones();
    test_ink_left();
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
