#ifndef CHORD_CORE_H
#define CHORD_CORE_H

/* The decision logic of the two-button gesture (input_chord.c), without any ESP-IDF or FreeRTOS call, so that it
 * can be tested on a host (see the notes of slice 2b). It is fed one sample of the two switches at a time and
 * answers with at most one event.
 *
 *   hold both buttons 5 s   -> level NETWORK: the confirmation screen of the network reset is asked for
 *   still both at 15 s      -> level FACTORY: the screen is replaced by the factory reset one
 *   release both            -> confirm mode: a SHORT press (< 500 ms) on the confirm button within 30 s runs the
 *                              reset; a short press on the other button, a longer press, both buttons again,
 *                              or 30 s without a press cancels. Nothing is erased in any other case.
 * One button alone never does anything here, however long it is held.
 *
 * Measured WHILE held (not at release), from the first sample where both are low; a release shorter than
 * CHORD_RELEASE_GRACE_MS (contact bounce) does not break the hold. A power-on starts DISARMED: both buttons
 * must have been seen released for CHORD_ARM_RELEASE_MS first, so a board powered up with the buttons held, or
 * with a stuck contact, never fires. A wake from light sleep keeps the state (RAM is kept), which is why the
 * hold of a user who presses both buttons to wake the board counts from the wake. */

#include <stdbool.h>
#include <stdint.h>

#define CHORD_ARM_RELEASE_MS        300
#define CHORD_RELEASE_GRACE_MS      120
#define CHORD_NETWORK_MS            5000
#define CHORD_FACTORY_MS            15000
/* The window to answer, from the moment the confirmation screen is on the display AND both buttons are up
 * (it was 15 s: the e-paper takes about 5 s to draw and the text has to be read) */
#define CHORD_CONFIRM_MS            30000
#define CHORD_SHORT_PRESS_MS        500
/* The confirmation screen did not come up within this time of the request (display not usable): give up */
#define CHORD_SHOW_TIMEOUT_MS       60000
/* The physical button that confirms: 2 = switch 2 = GPIO4, the top one of the board (the other cancels) */
#define CHORD_CONFIRM_SWITCH        2

typedef enum {
    CHORD_LEVEL_NONE = 0,
    CHORD_LEVEL_NETWORK = 1,
    CHORD_LEVEL_FACTORY = 2,
} chord_level_t;

typedef enum {
    CHORD_PHASE_DISARMED,       /* after a power-on, until both buttons were released */
    CHORD_PHASE_IDLE,
    CHORD_PHASE_HOLD,           /* both buttons low (level NONE until 5 s) */
    CHORD_PHASE_WAIT_UP,        /* a level was reached: waiting for both buttons up and the screen on display */
    CHORD_PHASE_CONFIRM,        /* waiting for a short press */
    CHORD_PHASE_COOLDOWN,       /* resolved: waiting for both buttons up */
} chord_phase_t;

typedef enum {
    CHORD_EV_NONE,
    CHORD_EV_SHOW,              /* draw the confirmation screen of core->level */
    CHORD_EV_REFUSED,           /* both held for 5 s but gestures are refused right now (OTA running) */
    CHORD_EV_CONFIRM,           /* run the reset of core->level */
    CHORD_EV_CANCEL_OTHER,      /* short press on the other button */
    CHORD_EV_CANCEL_LONG,       /* a press that was not short */
    CHORD_EV_CANCEL_BOTH,       /* both buttons pressed again */
    CHORD_EV_CANCEL_TIMEOUT,    /* CHORD_CONFIRM_MS without a press */
    CHORD_EV_CANCEL_NO_SCREEN,  /* the confirmation screen never came up */
} chord_event_t;

typedef struct {
    chord_phase_t   phase;
    chord_level_t   level;
    chord_level_t   shown_level;    /* level of the confirmation screen that is on the display (set by the UI side) */
    uint32_t        t_any_low;      /* last sample where at least one button was low */
    uint32_t        t_both_low;     /* last sample where both were low */
    uint32_t        t_hold_start;   /* HOLD: first sample of the hold */
    uint32_t        t_request;      /* when the first level was reached */
    uint32_t        t_confirm_start;
    uint32_t        t_gesture_end;  /* last sample at which a gesture (level reached) was in progress */
    bool            gesture_seen;   /* a level was reached at least once since the start */
    bool            refused;        /* HOLD: this hold reached 5 s while gestures were refused: it stays refused */
    bool            down[2];        /* CONFIRM: switch i+1 is held */
    uint32_t        down_since[2];
} chord_core_t;

#ifdef __cplusplus
extern "C" {
#endif

    /* now_ms: any monotonic millisecond clock (unsigned 32-bit arithmetic, wrap-safe). */
    void            chord_core_init(chord_core_t *c, uint32_t now_ms);

    /* sw1_low / sw2_low: the switch is pressed (the GPIO reads 0). allowed: false while an OTA runs (it must not
     * depend on the buttons: a refusal is final for the hold in progress). */
    chord_event_t   chord_core_step(chord_core_t *c, uint32_t now_ms, bool sw1_low, bool sw2_low, bool allowed);

    /* The UI side calls it once the confirmation screen of `level` is on the display. */
    void            chord_core_screen_shown(chord_core_t *c, chord_level_t level);

    /* A gesture is in progress (level reached, not resolved yet): the board must not sleep, and a press that
     * belongs to it must not be taken as a command. */
    bool            chord_core_gesture_active(const chord_core_t *c);

    /* True for a press that started at press_start_ms when it belongs to a gesture: it began before the gesture
     * ended (a button still held when the gesture was resolved, the press of the confirm or cancel button...). */
    bool            chord_core_owns_press(const chord_core_t *c, uint32_t press_start_ms);

#ifdef __cplusplus
}
#endif

#endif
