#ifndef WIDGET_FRAME_H
#define WIDGET_FRAME_H

/*
 * The frame of a widget: a line along the bottom and the right edge of its box, drawn INSIDE the box, so that several
 * small widgets side by side read as separate blocks (decision of 2026-12-09: it was on most widgets before the
 * round 4 redesign, which removed it; the large ones do not need it).
 *
 *   - One helper for every widget: widget_frame_apply() on the box, at every draw and every resize (the size comes
 *     from widget->width / widget->height, the size the user chose, not the size of the template).
 *   - The frame is style properties of the box itself (border on the right and bottom sides, drawn after the
 *     children), not an object: it survives lv_obj_clean() of the box and costs no LVGL object.
 *   - It takes no room from the content. The box keeps the content area it had: the width of the frame is taken
 *     back from the padding of the two sides it is on (the padding may become negative on a box that has none), so
 *     the positions of a design written for a box with no border (right and bottom anchors, percentages, flex
 *     layouts) stay exactly what they are. Nothing in a widget has to be moved for the frame, but nothing may be
 *     drawn in the last WIDGET_FRAME_WIDTH px of the right and bottom edges: the design keeps 8 px at least.
 *     "The content area it had" is what the box has when the helper is called, and a fresh lv_obj_create() carries the
 *     theme's 2 px border: a box that had its own padding or border sets border_width 0 and its padding first
 *     (a box that kept the room of its old border sets 8 px, and 8 + WIDGET_FRAME_WIDTH on the right and at the bottom: day_weather.c).
 *   - A box that is big in both directions (WIDGET_FRAME_BIG_W x WIDGET_FRAME_BIG_H or more) has no frame: it
 *     is a block of its own. A box that grows past the limit loses its frame, one that shrinks under it gets it
 *     back, the next time widget_frame_apply() is called.
 *
 * Look: 4 px, black, fully opaque, square corner. The old frame was 4 px black at 30 % opacity with a radius of 4;
 * on the panel (LVGL display in I1, blend of a colour with an opacity under 100 %: (255 - opa) * dest / 255 in
 * integers, 0 for a white pixel) that was already a solid black line. See ~/ekos-recovery/widget-borders/REPORT.md.
 *
 * Call with the LVGL lock held, like any LVGL call. A white box (block style) shows a black frame on black: no
 * visible frame, which is what that style wants.
 */

#include <stdbool.h>
#include "misc/lv_types.h"

#define WIDGET_FRAME_WIDTH      4       /* px */

/* A box this big or bigger in BOTH directions has no frame (the single rule: change it here). 480 x 320 is the
 * medium calendar; a calendar at its default 704 x 464 has none, one reduced to the small class 320 x 200 has one. */
#define WIDGET_FRAME_BIG_W      480
#define WIDGET_FRAME_BIG_H      320

#ifdef __cplusplus
extern "C" {
#endif

    /* True when a box of w x h gets a frame. Pure: no LVGL. */
    bool widget_frame_wanted(int w, int h);

    /* Puts the frame on `box` (or takes it off) according to w x h, the size of the box. Safe to call again and
     * again, and a NULL box does nothing. */
    void widget_frame_apply(lv_obj_t *box, int w, int h);

#ifdef __cplusplus
}
#endif

#endif /* WIDGET_FRAME_H */
