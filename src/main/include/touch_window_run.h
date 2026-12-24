#ifndef TOUCH_WINDOW_RUN_H
#define TOUCH_WINDOW_RUN_H

/* The touch window on the board (touch wake-up, lot 3, CONFIG_EKOS_TOUCH_WAKE). The rule (delays, cap, what the window offers) is
 * components/touch_wake/include/touch_window.h; this runs it with the hardware: it brings the display, LVGL and the touch panel up, waits
 * while the user touches the screen, brings the network up when a widget asks for it (wifi_on_demand.h), and puts everything back as it was
 * before the sleep. Called by the power manager task, which owns the display and the Wi-Fi at that moment, and nobody else. */

#include "sdkconfig.h"

#ifdef CONFIG_EKOS_TOUCH_WAKE

#include <stdbool.h>
#include <stdint.h>

#include "touch_window.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What the power manager lends the window: the parts of its own state the window must not reach into. */
typedef struct {
    bool (*button_low)(void);       /* one of the two switches is low now */
    void (*prepare_buttons)(void);  /* the switches as plain inputs: no wake source, no interrupt (the power manager's disable_gpio_wakeup()) */
    bool (*wifi_is_up)(void);       /* the station is up */
    void (*wifi_start)(void);       /* brings it up (power_manager_start_wifi_now()) */
    void (*wifi_stop)(void);        /* takes it down, quietly: this is not a cycle, the side bar must not be told that one failed */
} touch_window_env_t;

typedef struct {
    bool     opened;                /* false: the finger that woke the board is still on the screen, nothing was done but taking the switches' wake source away */
    touch_window_state_t end;       /* what ended it; GOING when a switch did */
    bool     button;                /* a switch went low: the board takes it as the wake-up of a button */
    bool     wifi_used;             /* a widget asked for the network (and it was brought down again) */
    uint32_t touches;               /* touches that counted */
    uint32_t ignored;               /* touches seen while the e-paper was refreshing */
    uint32_t duration_ms;           /* from the opening to the end, the wait for the widgets and the display included */
} touch_window_result_t;

/* Runs the whole window and returns when it is over (at once when `opened` is false). On return the display is asleep, LVGL's tick is stopped, the touch controller is awake
 * with no interrupt (touch_wake_sleep_begin() arms it again, or puts it to sleep), the Wi-Fi is down: the state the power manager has before
 * it sleeps. The caller works out what is left of its timer. */
void touch_window_run(const touch_window_env_t *env, touch_window_result_t *out);

#ifdef __cplusplus
}
#endif

#endif /* CONFIG_EKOS_TOUCH_WAKE */

#endif /* TOUCH_WINDOW_RUN_H */
