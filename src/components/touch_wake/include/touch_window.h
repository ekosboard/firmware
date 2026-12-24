#ifndef TOUCH_WINDOW_H
#define TOUCH_WINDOW_H

/* The touch window (touch wake-up, lot 3). Pure C, no ESP-IDF call: gcc on the host tests it (tests/host/run.sh). The hardware side is
 * main/touch_window_run.c.
 *
 * A touch that passed the pre-filter (touch_wake_sleep.h) wakes the board for a WINDOW: the e-paper is restored, LVGL and the touch panel
 * work, so the user can change the screen with the side bar or press a widget (http_button). No Wi-Fi, no HTTP server, no "Config mode"
 * screen: the configuration session stays the business of the switches. The window ends
 *   - TOUCH_WINDOW_IDLE_MS after the last touch that counts (every touch that counts starts the delay again), or
 *   - TOUCH_WINDOW_MAX_MS after it opened, touches or not (a hand resting on the screen, a noisy line: the cap is what bounds the energy),
 * and the board goes back to sleep for the REST of the timer it was in (touch_wake_rest(): a timer that ran out during the window is then
 * taken as the timer wake-up, a cycle).
 *
 * Two notions are kept apart on purpose (Raphael, 2026-12-22): the CAUSE of the wake-up (here a touch; later perhaps others) and what the
 * window OFFERS (the network on demand today; the HTTP server or a configuration screen could come). touch_window_offers() is the one
 * place that decides it, so that an option can be added without reshaping the window. */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Durations: the defaults of the Kconfig options (CONFIG_EKOS_TOUCH_WINDOW_IDLE_S, CONFIG_EKOS_TOUCH_WINDOW_MAX_S). */
#define TOUCH_WINDOW_IDLE_MS_DEFAULT    30000u
#define TOUCH_WINDOW_MAX_MS_DEFAULT     300000u
#define TOUCH_WINDOW_IDLE_MS_MIN        2000u       /* shorter than this the user cannot reach the screen again */

/* ------------------------------------------------------------------------------------------------------ what the window offers */

typedef enum {
    TOUCH_WINDOW_CAUSE_TOUCH = 0,   /* the only cause of a window in this version */
} touch_window_cause_t;

/* A bit set of what the open window offers. Only the first is built; the others are the places where the next ones go, they are never returned. */
#define TOUCH_WINDOW_OFFER_WIFI_ON_DEMAND   0x01u   /* a widget may ask for the network (wifi_on_demand.h); it is stopped when the window ends */
/* 0x02 the Wi-Fi at the opening, 0x04 the HTTP server, 0x08 a configuration screen: not built */

uint32_t touch_window_offers(touch_window_cause_t cause);

/* ------------------------------------------------------------------------------------------------------ the window */

typedef struct {
    uint32_t idle_ms;           /* the delay after the last touch that counts */
    uint32_t max_ms;            /* the cap, from the opening */
    int64_t  start_ms;          /* any clock that counts the time awake, in ms */
    int64_t  last_touch_ms;     /* the opening counts as a touch: the user has just touched the screen */
    uint32_t touches;           /* touches that counted since the opening */
    uint32_t ignored;           /* touches seen while the e-paper was refreshing (its noise looks like a finger) */
} touch_window_t;

/* The delays are kept in [TOUCH_WINDOW_IDLE_MS_MIN, ...] and the cap is at least the delay: a setting that makes no sense gives the defaults. */
void touch_window_open(touch_window_t *w, int64_t now_ms, uint32_t idle_ms, uint32_t max_ms);

/* A touch was seen at now_ms. `refreshing`: the e-paper was being refreshed (the high voltage of a refresh makes the controller report touches
 * that are not there): such a touch does not start the delay again. True when it counted. */
bool touch_window_touch(touch_window_t *w, int64_t now_ms, bool refreshing);

typedef enum {
    TOUCH_WINDOW_GOING = 0,
    TOUCH_WINDOW_END_IDLE,      /* no touch for idle_ms */
    TOUCH_WINDOW_END_MAX,       /* max_ms since the opening (wins when both are true) */
} touch_window_state_t;

touch_window_state_t touch_window_state(const touch_window_t *w, int64_t now_ms);

/* How long until the state can change if nothing touches the screen (0 when it has ended): a poll may sleep that long. */
uint32_t touch_window_remaining_ms(const touch_window_t *w, int64_t now_ms);

const char *touch_window_state_str(touch_window_state_t s);

#ifdef __cplusplus
}
#endif

#endif /* TOUCH_WINDOW_H */
