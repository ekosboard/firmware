#ifndef INPUT_CHORD_H
#define INPUT_CHORD_H

/* The two-button gesture that starts a reset of the board without ESP-IDF (decisions of 2026-11-30, see
 * chord_core.h for the exact rules and board_reset.h for what each reset does):
 *
 *   both buttons held 5 s   "network and access" reset      (a confirmation screen appears)
 *   both still held at 15 s "factory reset"                  (the screen is replaced)
 *   release, then ONE SHORT PRESS on the top button (switch 2, GPIO4) within 30 s: confirmed.
 *   the other button, a longer press, both buttons again, or 30 s without a press: cancelled, the screen that
 *   was up is drawn again and nothing is erased.
 *
 * It does not use the classification of input_manager_task.c (short / long / very long at release) and does not
 * change it. A small task of its own samples the two GPIOs every 50 ms, always, including while the input task
 * is suspended (it is, from CONFIG_EXIT until the end of the wake path of CONFIG_BEGIN_ISR, about 8 to 28 s after
 * a button wake-up): that is what makes a hold that starts at the wake-up count from the wake-up. A second task
 * draws the confirmation screens and runs the confirmed reset, so that the sampling never waits for the
 * e-paper. The only things the rest of the firmware sees are:
 *   - input_chord_swallow(): the input task drops the events of the presses that belong to a gesture, so that
 *     the confirm and cancel presses do not also change screen or end the config session;
 *   - input_chord_wait_idle(): the power manager does not go to sleep, and CONFIG_BEGIN_ISR does not open the
 *     setup access point, while a gesture is in progress;
 *   - the display flags of UI.h (ui_display_ready, ui_modal_*): nothing is drawn while the e-paper is being
 *     restored after a wake-up, and nothing replaces the confirmation screen. */

#include <stdbool.h>
#include <stdint.h>
#include "chord_core.h"
#include "input_manager.h"

/* The longest a gesture can last, for the callers that wait for it to end: a factory hold (CHORD_FACTORY_MS and a
 * little more), the screen (about 12 s from a wake-up), the answer (CHORD_CONFIRM_MS) and the redraw of the previous
 * screen (17 s for a widget screen), with some margin. About 72 s in the worst case (computed, not measured); 120 s
 * at the time of writing. */
#define INPUT_CHORD_WAIT_MS     (CHORD_FACTORY_MS + CHORD_CONFIRM_MS + 75000)

#ifdef __cplusplus
extern "C" {
#endif

    /* Creates the two tasks. Called by init_input_manager_task(), once the GPIOs are configured. */
    void    input_chord_init(void);

    /* True when the press that produced `event` belongs to a gesture (started before the gesture ended). */
    bool    input_chord_swallow(const input_event_t *event);

    /* A gesture is in progress (a level reached and not resolved) or a screen / reset is being handled. */
    bool    input_chord_busy(void);

    /* Blocks while input_chord_busy(), at most timeout_ms. Returns at once when no gesture is in progress. */
    void    input_chord_wait_idle(uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif
