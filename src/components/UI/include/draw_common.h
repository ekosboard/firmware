#ifndef DRAW_COMMON_H
#define DRAW_COMMON_H

/* Helpers to build a screen from absolute positions (design spec of 2026-11-09).
 *
 * The label boxes of the spec are already computed, so no lv_obj_align() is used:
 * every helper takes the x, y of the object and places it with lv_obj_set_pos().
 * Each helper also records the box the spec expects for `id`, and
 * draw_screen_report() compares those boxes with what LVGL actually produced. */

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

    ////////////////////////////////////////////////////////////////////////////////
    //  HELPERS (draw_common.c)
    //  x, y, w, h are the box the spec expects; wrap labels use w as their width.
    ////////////////////////////////////////////////////////////////////////////////

    /* A new, empty white screen. Starts a new list of expected boxes. */
    lv_obj_t    *draw_screen_new(void);
    lv_obj_t    *draw_label(lv_obj_t *scr, const char *id, const lv_font_t *font,
                            const char *text, int x, int y, int w, int h);
    lv_obj_t    *draw_label_wrap(lv_obj_t *scr, const char *id, const lv_font_t *font,
                                 const char *text, int x, int y, int w, int h);
    /* An icon is a one-character label in the icon font (ICON_* macro of icons.h). */
#define draw_icon   draw_label
    lv_obj_t    *draw_rect(lv_obj_t *scr, const char *id, int x, int y, int w, int h);
    /* Width in px of a single-line text. */
    int         draw_text_width(const lv_font_t *font, const char *text);
    /* `text` cut with "..." so that it fits max_w px (copied into buf); returns buf. */
    const char  *draw_fit_text(char *buf, size_t len, const lv_font_t *font, const char *text, int max_w);
    /* A transparent group: its children (draw_label_in) are placed relative to it, and a change of the group
     * invalidates one area of the e-paper (one partial refresh) instead of one per child. */
    lv_obj_t    *draw_group(lv_obj_t *scr, const char *id, int x, int y, int w, int h);
    lv_obj_t    *draw_label_in(lv_obj_t *parent, const lv_font_t *font, const char *text, int x, int y);
    lv_obj_t    *draw_frame(lv_obj_t *scr, const char *id, int x, int y, int w, int h,
                            int border);
    lv_obj_t    *draw_logo(lv_obj_t *scr, const char *id, int x, int y, int w, int h);
    lv_obj_t    *draw_qr(lv_obj_t *scr, const char *id, int x, int y, int size,
                         const char *payload);
    /* Object of the last screen built, by the id given to the helper (NULL if unknown). */
    lv_obj_t    *draw_find(const char *id);
    /* Logs every object whose LVGL box differs from the spec box; returns how many.
     * Call with the LVGL lock held, after the screen has been built. */
    int         draw_screen_report(lv_obj_t *scr, const char *name);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif
