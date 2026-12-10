#include "widget_frame.h"
#include "core/lv_obj.h"

/* See widget_frame.h. Everything here is a style property of the box: no object, nothing to free. */

#define SEL     (LV_PART_MAIN | LV_STATE_DEFAULT)

bool widget_frame_wanted(int w, int h)
{
    return !(w >= WIDGET_FRAME_BIG_W && h >= WIDGET_FRAME_BIG_H);
}

/* What the four sides take from the box (padding, plus the border on the sides that have one). */
typedef struct {
    int32_t left, top, right, bottom;
} space_t;

static space_t space_of(lv_obj_t *box)
{
    space_t s = {
        .left = lv_obj_get_style_space_left(box, LV_PART_MAIN),
        .top = lv_obj_get_style_space_top(box, LV_PART_MAIN),
        .right = lv_obj_get_style_space_right(box, LV_PART_MAIN),
        .bottom = lv_obj_get_style_space_bottom(box, LV_PART_MAIN),
    };
    return s;
}

void widget_frame_apply(lv_obj_t *box, int w, int h)
{
    if (box == NULL)
        return;

    const space_t before = space_of(box);

    if (widget_frame_wanted(w, h))
    {
        lv_obj_set_style_border_color(box, lv_color_black(), SEL);
        lv_obj_set_style_border_opa(box, LV_OPA_COVER, SEL);
        lv_obj_set_style_border_side(box, (lv_border_side_t)(LV_BORDER_SIDE_RIGHT | LV_BORDER_SIDE_BOTTOM), SEL);
        lv_obj_set_style_border_width(box, WIDGET_FRAME_WIDTH, SEL);
        lv_obj_set_style_border_post(box, true, SEL);       /* above the children, whatever they draw */
        lv_obj_set_style_radius(box, 0, SEL);
    }
    else
    {
        lv_obj_set_style_border_width(box, 0, SEL);
    }

    /* The frame is inside the box and takes nothing from the content: what the border now takes (or gives back) is
     * taken from (given to) the padding of the same side, so that the content area is the one the box had before.
     * Run again with nothing changed, the difference is zero: no drift. */
    const space_t after = space_of(box);
    if (after.left != before.left)
        lv_obj_set_style_pad_left(box, lv_obj_get_style_pad_left(box, LV_PART_MAIN) + before.left - after.left, SEL);
    if (after.top != before.top)
        lv_obj_set_style_pad_top(box, lv_obj_get_style_pad_top(box, LV_PART_MAIN) + before.top - after.top, SEL);
    if (after.right != before.right)
        lv_obj_set_style_pad_right(box, lv_obj_get_style_pad_right(box, LV_PART_MAIN) + before.right - after.right, SEL);
    if (after.bottom != before.bottom)
        lv_obj_set_style_pad_bottom(box, lv_obj_get_style_pad_bottom(box, LV_PART_MAIN) + before.bottom - after.bottom, SEL);
}
