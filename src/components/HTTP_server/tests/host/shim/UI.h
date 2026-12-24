/* Host shim of UI.h: the display the screen handlers read and write (tests/host/test_screens.c). */
#ifndef SHIM_UI_H
#define SHIM_UI_H

#include <stdint.h>

#define MAX_SCREEN  3

typedef struct screen_s
{
    uint16_t    schedule_start;
    uint16_t    schedule_end;
} screen_t;

typedef struct display_s
{
    screen_t    screen[MAX_SCREEN];
    uint8_t     active_screen;
} display_t;

display_t *get_main_display(void);

#endif
