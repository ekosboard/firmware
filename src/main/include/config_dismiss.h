#pragma once

#include <stdbool.h>

/* Dismisses the "Config mode" screen: the widgets of the active screen replace it (draw, load, full refresh, as
 * draw_active_screen() does), then the data they lack are fetched. The HTTP server and the config window timer are
 * not touched, and nothing shows the screen again in the same window.
 *
 * config_dismiss_press(): called by the input task for a short press. True when "Config mode" was on the display:
 * the press is consumed (it must not also turn to the next screen). config_dismiss_register(): the tap of the
 * GT911 variant calls the same code (the standard variant has no touch: nothing ever calls it). */
bool config_dismiss_press(void);
void config_dismiss_register(void);
