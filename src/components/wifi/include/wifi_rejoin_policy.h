#ifndef WIFI_REJOIN_POLICY_H
#define WIFI_REJOIN_POLICY_H

/* When the station tries its saved network again during a configuration window (ekos-firmware#72).
 *
 * The event handler (event.c) gives a lost link 5 retries (6 scans, about 15 s with the router away), then stops: the
 * station stays idle until the window ends (CONFIG_EXIT tries once) or the board restarts. A board left in the config
 * state (HTTP server up, up to an hour) therefore never came back when the router did.
 *
 * This is the decision part, pure C: no ESP-IDF call, gcc on the host tests it (components/wifi/tests/host/). The
 * timer, the radio and the event group are in wifi_rejoin.c, which only reads the context and does what is decided.
 *
 * Rules:
 * - Only while the configuration window is open (wifi_rejoin_window()). A timer wake of the cycle is never concerned:
 *   the board is asleep with the radio off, and the next cycle is an attempt of its own.
 * - Never while the setup access point is open or the station is on hold: the station stays idle there (a station
 *   that keeps scanning degrades the access point, slice 1), and PUT /wifi/connect decides.
 * - One attempt per round, not the 6 scans of the handler: the radio scans for about 2.4 s per round.
 * - Slow and bounded: the first round 30 s after the failure, then 60 s, then every 2 minutes until the link is back or
 *   the window ends. No round while an attempt is running, a network switch is in progress, or the station is linked and
 *   only waits for an address (the DHCP client of lwIP goes on by itself). */

#include <stdbool.h>
#include <stdint.h>

#define WIFI_REJOIN_FIRST_MS    (30 * 1000)
#define WIFI_REJOIN_MAX_MS      (120 * 1000)

typedef enum {
    WIFI_REJOIN_LINK_IDLE = 0,      /* no attempt yet, or the station is stopped */
    WIFI_REJOIN_LINK_CONNECTING,    /* an attempt is running, retries included */
    WIFI_REJOIN_LINK_CONNECTED,     /* the station has an address */
    WIFI_REJOIN_LINK_FAILED         /* the last attempt ended without a link */
} wifi_rejoin_link_t;

/* What wifi_rejoin.c reads from the rest of the firmware, once per decision. */
typedef struct {
    bool                sta_started;    /* the Wi-Fi driver runs (wifi_sta_is_started()) */
    bool                setup_ap;       /* the setup access point is open, or the station is on hold */
    bool                switching;      /* a network switch asked by the app is in progress */
    bool                associated;     /* linked to a router, waiting for an address */
    wifi_rejoin_link_t  link;
} wifi_rejoin_ctx_t;

typedef struct {
    bool        window_open;    /* the configuration window is open */
    bool        armed;          /* the timer is, or is about to be, running */
    uint32_t    tries;          /* rounds made since the link was lost (the backoff step) */
} wifi_rejoin_t;

typedef enum {
    WIFI_REJOIN_STOP = 0,   /* nothing to do, do not arm the timer again */
    WIFI_REJOIN_WAIT,       /* not now (something else is at work), arm the timer again */
    WIFI_REJOIN_TRY         /* make one attempt now, arm the timer again */
} wifi_rejoin_action_t;

typedef struct {
    wifi_rejoin_action_t    action;
    uint32_t                next_ms;    /* delay of the next timer, 0 for STOP */
} wifi_rejoin_step_t;

#ifdef __cplusplus
extern "C" {
#endif

    /* Delay after `tries` rounds: 30 s, 60 s, then 120 s for ever. */
    uint32_t            wifi_rejoin_delay_ms(uint32_t tries);

    void                wifi_rejoin_init(wifi_rejoin_t *r);

    /* The window opens (open true) or closes. Returns the delay of the first timer, 0 for none: the timer is wanted when
     * the window opens on a link that is already lost (FAILED). A closing window disarms. */
    uint32_t            wifi_rejoin_window(wifi_rejoin_t *r, bool open, const wifi_rejoin_ctx_t *c);

    /* An attempt ended without a link (retries used up, or the watchdog). Returns the delay of the timer to arm, 0 when
     * none is wanted or it is armed already. */
    uint32_t            wifi_rejoin_failed(wifi_rejoin_t *r, const wifi_rejoin_ctx_t *c);

    /* The station got an address: the backoff starts again, the timer is not wanted. */
    void                wifi_rejoin_connected(wifi_rejoin_t *r);

    /* The Wi-Fi driver was stopped: nothing to rejoin, the window is over for this module. */
    void                wifi_rejoin_stopped(wifi_rejoin_t *r);

    /* The timer fired. */
    wifi_rejoin_step_t  wifi_rejoin_timer(wifi_rejoin_t *r, const wifi_rejoin_ctx_t *c);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /* WIFI_REJOIN_POLICY_H */
