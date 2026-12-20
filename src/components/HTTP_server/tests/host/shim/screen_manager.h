/* Host shim of screen_manager.h: what the screen handlers ask of the screen manager. */
#ifndef SHIM_SCREEN_MANAGER_H
#define SHIM_SCREEN_MANAGER_H

#include <stdint.h>

typedef enum { SCREEN_ACTION_DRAW_ONLY = 1, SCREEN_ACTION_SHOW = 2 } screen_action_t;

void notify_screen_manager(screen_action_t action, uint8_t screen_id);

#endif
