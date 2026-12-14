/* The frame of the widgets (widget_frame.c, the real file) on the REAL LVGL 9.2.2, drawing into an I1 display like the
 * panel. What is checked:
 *   1. the rule: no frame on a box that is WIDGET_FRAME_BIG_W x WIDGET_FRAME_BIG_H or more in both directions;
 *   2. the pixels: a black line of WIDGET_FRAME_WIDTH px along the right and the bottom edges, inside the box, nothing
 *      on the other two edges, nothing outside; above a child that covers the whole box; still there after lv_obj_clean();
 *   3. the content area of the box is the one it had without the frame (a box with no padding, and a box built the old
 *      way with lv_obj_create() and a padding of 8), so that nothing a widget places moves: a child aligned to the
 *      bottom right corner stays on the corner;
 *   4. apply again and again: nothing drifts; the frame goes when the box grows to the limit and comes back when it
 *      shrinks, with the padding it had at each step.
 * Built by run-frame.sh. Exit status 0 = all pass. */
#include "lvgl.h"
#include "widget_frame.h"
#include <stdio.h>
#include <string.h>

#define W 800
#define H 480
#define STRIDE ((W + 7) / 8)

static uint8_t g_buf[STRIDE * H + 8] __attribute__((aligned(64)));
static lv_display_t *g_disp;
static lv_obj_t *g_screen;
static int g_failed, g_checks;

#define CHECK(cond, ...)                                                    \
    do {                                                                    \
        g_checks++;                                                         \
        if (!(cond)) {                                                      \
            g_failed++;                                                     \
            printf("FAIL line %d: %s  (", __LINE__, #cond);                 \
            printf(__VA_ARGS__);                                            \
            printf(")\n");                                                  \
        }                                                                   \
    } while (0)

static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    (void)a;
    (void)px;
    lv_display_flush_ready(d);
}

/* 1 = white, 0 = black (the panel's I1: the luminance over 128 is 1) */
static int pixel(int x, int y)
{
    return (g_buf[8 + y * STRIDE + x / 8] >> (7 - x % 8)) & 1;
}

static void new_screen(void)
{
    lv_obj_t *old = g_screen;
    g_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(g_screen, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(g_screen, LV_OPA_COVER, LV_PART_MAIN);
    lv_screen_load(g_screen);
    if (old != NULL)
        lv_obj_delete(old);
}

static void render(void)
{
    lv_obj_update_layout(g_screen);
    lv_refr_now(g_disp);
}

/* the box of the redesigned widgets: no border, no padding, no radius, transparent */
static lv_obj_t *plain_box(int x, int y, int w, int h)
{
    lv_obj_t *box = lv_obj_create(g_screen);
    lv_obj_remove_style_all(box);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, w, h);
    return box;
}

/* the box of the widgets that were not redesigned (simple_date, day_weather ...): lv_obj_create(), the theme, a padding
 * of 8, no background, a flex layout */
static lv_obj_t *old_box(int x, int y, int w, int h)
{
    lv_obj_t *box = lv_obj_create(g_screen);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, w, h);
    lv_obj_set_style_pad_all(box, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(box, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_layout(box, LV_LAYOUT_FLEX, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_flex_flow(box, LV_FLEX_FLOW_COLUMN, LV_PART_MAIN | LV_STATE_DEFAULT);
    return box;
}

static void content_of(lv_obj_t *box, lv_area_t *a)
{
    lv_obj_update_layout(box);
    lv_obj_get_content_coords(box, a);
}

static bool same_area(const lv_area_t *a, const lv_area_t *b)
{
    return a->x1 == b->x1 && a->y1 == b->y1 && a->x2 == b->x2 && a->y2 == b->y2;
}

/* the box at (x, y) of w x h: the frame is on its right and bottom edges only */
static void check_frame_pixels(const char *what, int x, int y, int w, int h, bool framed)
{
    const int bw = WIDGET_FRAME_WIDTH;
    const int midx = x + w / 2, midy = y + h / 2;
    const int black = framed ? 0 : 1;               /* what the band must read: 0 black, 1 white */

    for (int d = 0; d < bw; d++)
    {
        CHECK(pixel(x + w - 1 - d, midy) == black, "%s: right band %d px from the edge is %d", what, d, pixel(x + w - 1 - d, midy));
        CHECK(pixel(midx, y + h - 1 - d) == black, "%s: bottom band %d px from the edge is %d", what, d, pixel(midx, y + h - 1 - d));
    }
    /* just inside the band, and on the other two edges: white (the box is transparent on a white screen) */
    CHECK(pixel(x + w - 1 - bw, midy) == 1, "%s: the pixel inside the right band is black", what);
    CHECK(pixel(midx, y + h - 1 - bw) == 1, "%s: the pixel above the bottom band is black", what);
    CHECK(pixel(x, midy) == 1, "%s: the left edge is black", what);
    CHECK(pixel(midx, y) == 1, "%s: the top edge is black", what);
    /* nothing outside the box */
    CHECK(pixel(x + w, midy) == 1, "%s: black just right of the box", what);
    CHECK(pixel(midx, y + h) == 1, "%s: black just under the box", what);
    CHECK(pixel(x - 1, midy) == 1, "%s: black just left of the box", what);
    CHECK(pixel(midx, y - 1) == 1, "%s: black just above the box", what);
}

static void test_rule(void)
{
    static const struct { int w, h; bool wanted; } t[] = {
        { 200, 120, true }, { 320, 200, true }, { 400, 240, true }, { 400, 200, true }, { 479, 320, true }, { 480, 319, true },
        { 480, 320, false }, { 480, 480, false }, { 704, 464, false }, { 800, 480, false }, { 4000, 100, true }, { 100, 4000, true },
        { 0, 0, true },
    };
    for (unsigned i = 0; i < sizeof(t) / sizeof(t[0]); i++)
        CHECK(widget_frame_wanted(t[i].w, t[i].h) == t[i].wanted, "%dx%d wanted=%d", t[i].w, t[i].h, widget_frame_wanted(t[i].w, t[i].h));
    CHECK(WIDGET_FRAME_BIG_W == 480 && WIDGET_FRAME_BIG_H == 320, "the limit is 480 x 320");
}

static void test_plain_box(void)
{
    new_screen();
    lv_obj_t *box = plain_box(100, 50, 280, 160);
    lv_area_t before, after;
    content_of(box, &before);
    CHECK(before.x2 - before.x1 + 1 == 280 && before.y2 - before.y1 + 1 == 160, "a plain box: the content area is the box");

    /* a child stuck to the bottom right corner of the content area (the right and bottom anchors of the designs) */
    lv_obj_t *corner = lv_obj_create(box);
    lv_obj_remove_style_all(corner);
    lv_obj_set_size(corner, 20, 10);
    lv_obj_align(corner, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    lv_obj_set_style_bg_color(corner, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(corner, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_update_layout(box);
    lv_area_t corner_before;
    lv_obj_get_coords(corner, &corner_before);

    widget_frame_apply(box, 280, 160);
    content_of(box, &after);
    CHECK(same_area(&before, &after), "the content area moved: %d,%d..%d,%d -> %d,%d..%d,%d", (int)before.x1, (int)before.y1,
          (int)before.x2, (int)before.y2, (int)after.x1, (int)after.y1, (int)after.x2, (int)after.y2);
    lv_area_t corner_after;
    lv_obj_get_coords(corner, &corner_after);
    CHECK(same_area(&corner_before, &corner_after), "the child stuck to the corner moved");
    CHECK(lv_obj_get_style_border_width(box, LV_PART_MAIN) == WIDGET_FRAME_WIDTH, "border width %d", (int)lv_obj_get_style_border_width(box, LV_PART_MAIN));
    CHECK(lv_obj_get_style_border_side(box, LV_PART_MAIN) == (LV_BORDER_SIDE_RIGHT | LV_BORDER_SIDE_BOTTOM), "border sides");
    CHECK(lv_obj_get_style_pad_left(box, LV_PART_MAIN) == 0 && lv_obj_get_style_pad_top(box, LV_PART_MAIN) == 0, "left and top padding untouched");
    CHECK(lv_obj_get_style_pad_right(box, LV_PART_MAIN) == -WIDGET_FRAME_WIDTH && lv_obj_get_style_pad_bottom(box, LV_PART_MAIN) == -WIDGET_FRAME_WIDTH,
          "the padding of the frame sides takes the border back: %d, %d", (int)lv_obj_get_style_pad_right(box, LV_PART_MAIN),
          (int)lv_obj_get_style_pad_bottom(box, LV_PART_MAIN));

    render();
    check_frame_pixels("plain box 280x160", 100, 50, 280, 160, true);

    /* a child as big as the box, opaque white: the frame is still on top (border_post) */
    lv_obj_t *cover = lv_obj_create(box);
    lv_obj_remove_style_all(cover);
    lv_obj_set_size(cover, 280, 160);
    lv_obj_set_style_bg_color(cover, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(cover, LV_OPA_COVER, LV_PART_MAIN);
    render();
    check_frame_pixels("plain box under a white child", 100, 50, 280, 160, true);

    /* lv_obj_clean() (the weather view does it at every render, http_button at every rebuild) keeps it */
    lv_obj_clean(box);
    render();
    check_frame_pixels("plain box after lv_obj_clean", 100, 50, 280, 160, true);

    /* again and again: nothing drifts */
    for (int i = 0; i < 5; i++)
        widget_frame_apply(box, 280, 160);
    content_of(box, &after);
    CHECK(same_area(&before, &after), "the content area moved after 6 calls");
    CHECK(lv_obj_get_style_pad_right(box, LV_PART_MAIN) == -WIDGET_FRAME_WIDTH, "the padding drifted: %d", (int)lv_obj_get_style_pad_right(box, LV_PART_MAIN));
}

static void test_old_box(void)
{
    new_screen();
    lv_obj_t *box = old_box(20, 30, 400, 200);
    lv_area_t before, after;
    content_of(box, &before);
    /* what the right and bottom sides take from the box before the frame: the padding of 8 and the border of the theme */
    const int32_t sr0 = lv_obj_get_style_space_right(box, LV_PART_MAIN), sb0 = lv_obj_get_style_space_bottom(box, LV_PART_MAIN);
    CHECK(sr0 >= 8 && sb0 >= 8, "space before the frame: %d, %d", (int)sr0, (int)sb0);

    widget_frame_apply(box, 400, 200);
    const int32_t pr_framed = lv_obj_get_style_pad_right(box, LV_PART_MAIN), pb_framed = lv_obj_get_style_pad_bottom(box, LV_PART_MAIN);
    CHECK(pr_framed == sr0 - WIDGET_FRAME_WIDTH && pb_framed == sb0 - WIDGET_FRAME_WIDTH, "the frame is paid by the padding: %d, %d",
          (int)pr_framed, (int)pb_framed);
    content_of(box, &after);
    CHECK(same_area(&before, &after), "old box: the content area moved: %d,%d..%d,%d -> %d,%d..%d,%d", (int)before.x1, (int)before.y1,
          (int)before.x2, (int)before.y2, (int)after.x1, (int)after.y1, (int)after.x2, (int)after.y2);
    render();
    check_frame_pixels("old box 400x200", 20, 30, 400, 200, true);

    /* the user makes it big: the frame goes, the content area stays, the padding the widget set comes back */
    lv_obj_set_size(box, 480, 320);
    lv_area_t big_before;
    widget_frame_apply(box, 480, 320);
    content_of(box, &big_before);
    CHECK(lv_obj_get_style_border_width(box, LV_PART_MAIN) == 0, "a big box has no border");
    CHECK(lv_obj_get_style_space_right(box, LV_PART_MAIN) == sr0 && lv_obj_get_style_space_bottom(box, LV_PART_MAIN) == sb0,
          "what the sides take after the frame went: %d, %d", (int)lv_obj_get_style_space_right(box, LV_PART_MAIN),
          (int)lv_obj_get_style_space_bottom(box, LV_PART_MAIN));
    CHECK(big_before.x2 - big_before.x1 + 1 == (after.x2 - after.x1 + 1) + 80 && big_before.y2 - big_before.y1 + 1 == (after.y2 - after.y1 + 1) + 120,
          "big: the content area grows with the box and nothing else: %d x %d", (int)(big_before.x2 - big_before.x1 + 1), (int)(big_before.y2 - big_before.y1 + 1));
    render();
    check_frame_pixels("old box 480x320", 20, 30, 480, 320, false);

    /* and back under the limit: the frame is back with the same padding as the first time */
    lv_obj_set_size(box, 479, 320);
    widget_frame_apply(box, 479, 320);
    CHECK(lv_obj_get_style_border_width(box, LV_PART_MAIN) == WIDGET_FRAME_WIDTH, "479x320 has a frame");
    CHECK(lv_obj_get_style_pad_right(box, LV_PART_MAIN) == pr_framed && lv_obj_get_style_pad_bottom(box, LV_PART_MAIN) == pb_framed,
          "padding back at the framed value: %d", (int)lv_obj_get_style_pad_right(box, LV_PART_MAIN));
    render();
    check_frame_pixels("old box 479x320", 20, 30, 479, 320, true);

    /* a box that never had a frame and is big at its first call: no border, nothing else changed */
    new_screen();
    lv_obj_t *calendar = old_box(8, 8, 704, 464);
    lv_area_t c_before, c_after;
    content_of(calendar, &c_before);
    widget_frame_apply(calendar, 704, 464);
    content_of(calendar, &c_after);
    CHECK(same_area(&c_before, &c_after), "big box at its first call: the content area moved");
    render();
    check_frame_pixels("calendar 704x464", 8, 8, 704, 464, false);
}

/* The frame the widgets had before the redesign (4 px, black at 30 % opacity, radius 4, right and bottom sides) against
 * the new one, on the I1 display: LVGL blends a colour with an opacity under 100 % into a 1-bit pixel as
 * (255 - opa) * old / 255 in integers, which is 0 over white, so 30 % black is black: the two are the same line. They
 * differ at the rounded corner only. */
static void test_old_look(void)
{
    static uint8_t old_look[STRIDE * H];
    new_screen();
    lv_obj_t *box = lv_obj_create(g_screen);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, 100, 50);
    lv_obj_set_size(box, 280, 160);
    lv_obj_set_style_radius(box, 4, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(box, lv_color_hex(0xff000000), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(box, LV_OPA_30, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(box, 4, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_side(box, (lv_border_side_t)(LV_BORDER_SIDE_RIGHT | LV_BORDER_SIDE_BOTTOM), LV_PART_MAIN | LV_STATE_DEFAULT);
    render();
    memcpy(old_look, g_buf + 8, sizeof(old_look));
    check_frame_pixels("old frame 30 %", 100, 50, 280, 160, true);     /* it is a black line */

    new_screen();
    box = plain_box(100, 50, 280, 160);
    widget_frame_apply(box, 280, 160);
    render();

    int diff = 0;
    for (int y = 50; y < 50 + 160; y++)
        for (int x = 100; x < 100 + 280; x++)
            if (((old_look[y * STRIDE + x / 8] >> (7 - x % 8)) & 1) != pixel(x, y))
                diff++;
    printf("old frame (radius 4, 30 %%) against the new one (square): %d pixels differ in the box\n", diff);
    CHECK(diff <= 12, "the old and the new frame differ by %d px (the rounded corner only)", diff);
}


/* The widgets that had their own 4 px border (simple_date, day_weather, seedbox_monitoring, the calendars) keep the content
 * area they had: 8 px of padding and the border's 4 px on the right and at the bottom. They say it before the helper
 * (border 0, padding 8, 12, 12 right and bottom); with the frame, without it (a big box), or after a resize across the
 * limit, the content area is the old one. */
static void check_room(const char *what, lv_obj_t *box, int w, int h)
{
    lv_obj_update_layout(g_screen);
    lv_area_t a;
    lv_obj_get_content_coords(box, &a);
    CHECK(a.x1 == 100 + 8 && a.y1 == 50 + 8 && a.x2 == 100 + w - 1 - 12 && a.y2 == 50 + h - 1 - 12,
          "%s: content area (%d,%d)-(%d,%d)", what, (int)a.x1, (int)a.y1, (int)a.x2, (int)a.y2);
}

static void test_old_style_room(void)
{
    /* the old box: pad 8, 4 px border on the right and bottom */
    new_screen();
    lv_obj_t *old_box = plain_box(100, 50, 280, 160);
    lv_obj_set_style_pad_all(old_box, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(old_box, 4, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_side(old_box, (lv_border_side_t)(LV_BORDER_SIDE_RIGHT | LV_BORDER_SIDE_BOTTOM), LV_PART_MAIN | LV_STATE_DEFAULT);
    check_room("old box", old_box, 280, 160);

    static const struct { int w, h; } sizes[] = { { 280, 160 }, { 704, 464 }, { 480, 320 }, { 479, 320 } };
    for (unsigned i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++)
    {
        new_screen();
        lv_obj_t *box = lv_obj_create(g_screen);                      /* the theme's border and padding are on it */
        lv_obj_set_pos(box, 100, 50);
        lv_obj_set_size(box, sizes[i].w, sizes[i].h);
        lv_obj_set_style_pad_all(box, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_border_width(box, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_pad_right(box, 8 + WIDGET_FRAME_WIDTH, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_pad_bottom(box, 8 + WIDGET_FRAME_WIDTH, LV_PART_MAIN | LV_STATE_DEFAULT);
        widget_frame_apply(box, sizes[i].w, sizes[i].h);
        char what[64];
        snprintf(what, sizeof(what), "old-style box %dx%d", sizes[i].w, sizes[i].h);
        check_room(what, box, sizes[i].w, sizes[i].h);
        /* the update calls the helper again, with another size: the room does not move */
        widget_frame_apply(box, sizes[i].w, sizes[i].h);
        check_room("same size again", box, sizes[i].w, sizes[i].h);
        lv_obj_set_size(box, sizes[i].w < 480 ? 600 : 300, sizes[i].h < 320 ? 400 : 200);
        widget_frame_apply(box, sizes[i].w < 480 ? 600 : 300, sizes[i].h < 320 ? 400 : 200);
        lv_obj_update_layout(g_screen);
        lv_area_t a;
        lv_obj_get_content_coords(box, &a);
        CHECK(a.x1 == 108 && a.y1 == 58, "%s: after a resize across the limit the content starts at (%d,%d)", what, (int)a.x1, (int)a.y1);
    }
}

static void test_null(void)
{
    widget_frame_apply(NULL, 100, 100);     /* a widget that was never drawn: must not crash */
    CHECK(true, "NULL");
}

int main(void)
{
    lv_init();
    g_disp = lv_display_create(W, H);
    lv_display_set_flush_cb(g_disp, flush_cb);
    lv_display_set_color_format(g_disp, LV_COLOR_FORMAT_I1);
    lv_display_set_buffers(g_disp, g_buf, NULL, sizeof(g_buf), LV_DISPLAY_RENDER_MODE_FULL);

    test_rule();
    test_null();
    test_plain_box();
    test_old_style_room();
    test_old_box();
    test_old_look();

    printf("widget frame: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
