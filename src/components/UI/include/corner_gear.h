#ifndef CORNER_GEAR_H
#define CORNER_GEAR_H

#include <stdbool.h>

/*
 * The small gear of a silent configuration session (HTTP API 0.8.0, `display: silent`) when the side bar cannot carry
 * the sign: the bar is not on the screen that is shown. It is an object of the LVGL top layer (lv_layer_top()), so it
 * stays over whatever screen is loaded, and a partial refresh of its own area (40 x 40) is all the e-paper gets when it
 * is drawn or taken away: LVGL renders the dirty area into the full frame buffer (render mode DIRECT, init_lvgl.c),
 * the flush callback sends that area only, and the area of a deleted object is redrawn from the screen below it.
 *
 * Top right corner, 8 px from the edges: the place of the gear of the side bar (its STATUS zone is the top of the right
 * edge), so the user looks in one place. White ground and a 2 px black outline keep the glyph readable over any widget.
 * Not clickable. The glyph is ICON_SYSTEM_GEAR of symbol_nerdfont_28, the one the alert box of the bar uses.
 *
 * Both functions take the LVGL lock (recursive) and are called from a task of the firmware, never from the LVGL task.
 * Every other part of the firmware stays unaware of the object: it is created at the start of a silent session
 * (state_config_handler.c) and deleted when the session ends (CONFIG_EXIT), before the widgets are drawn again.
 */

#define CORNER_GEAR_SIZE    40          /* square, in pixels */
#define CORNER_GEAR_MARGIN  8           /* from the top and from the right edge of the display */

#ifdef __cplusplus
extern "C" {
#endif

/* Draws the gear (a no-op when it is already there). False when LVGL stayed busy longer than `lock_ms`: nothing was drawn. */
bool corner_gear_show(int lock_ms);

/* Takes the gear away (a no-op when it is not there). The area is redrawn by LVGL at its next pass; wait for the flush
 * (epd_wait_flush_complete) when the next thing to do needs the display. True when an object was deleted. */
bool corner_gear_hide(int lock_ms);

#ifdef __cplusplus
}
#endif

#endif
