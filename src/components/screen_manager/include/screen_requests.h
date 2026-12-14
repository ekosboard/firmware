#ifndef SCREEN_REQUESTS_H
#define SCREEN_REQUESTS_H

/* The requests waiting for the screen manager task: a small FIFO, pure C (no FreeRTOS), so that its rules are tested
 * on the host (components/screen_manager/tests/host).
 *
 * Why not a task notification: the requests used to be a FreeRTOS task notification sent with eSetValueWithOverwrite,
 * which holds ONE value. While the task was busy (a refresh of the e-paper takes several seconds) a second request
 * replaced the first one, and what the first one asked for never happened: the DRAW_ONLY of the screen scheduler,
 * replaced by its own FORCE_REFRESH, left the widgets of the new screen undrawn (ekos-firmware#67 and its follow-up).
 *
 * The rules:
 *  - first in, first out: every request is served, in the order it was made;
 *  - a request equal to the last one still waiting (same action, same screen) is not added: every action is idempotent,
 *    and a second full refresh would cost several seconds of e-paper for nothing (two quick presses, two refreshes);
 *  - when SCREEN_REQUESTS_MAX requests already wait, the OLDEST waiting one is dropped and the new one is added, which
 *    is what the single slot did (the last request wins). It takes a burst of more than SCREEN_REQUESTS_MAX requests
 *    during one e-paper refresh to get there;
 *  - "busy" is true from the moment the task takes a request until it says it is done, so that "idle" means nothing
 *    waits and nothing is being served (the update manager waits for it before it updates the widgets of the screen).
 *
 * Not thread safe: the caller holds a lock around every call (screen_manager_task.c uses a spinlock). A zeroed
 * screen_requests_t is a valid empty queue. */

#include <stdbool.h>
#include <stdint.h>

#define SCREEN_REQUESTS_MAX     8

typedef struct {
    uint8_t     action;         /* SCREEN_ACTION_* */
    uint8_t     screen_id;
} screen_request_t;

typedef enum {
    SCREEN_REQUEST_QUEUED = 0,          /* added at the end */
    SCREEN_REQUEST_MERGED,              /* equal to the last waiting request: nothing added */
    SCREEN_REQUEST_DROPPED_OLDEST,      /* the queue was full: the oldest waiting request was dropped, this one added */
} screen_request_result_t;

typedef struct {
    screen_request_t    items[SCREEN_REQUESTS_MAX];
    uint8_t             head;           /* index of the oldest waiting request */
    uint8_t             count;          /* waiting requests */
    bool                busy;           /* a request was taken and is not done yet */
    uint32_t            pushed;         /* statistics since the boot */
    uint32_t            merged;
    uint32_t            dropped;
} screen_requests_t;

#ifdef __cplusplus
extern "C" {
#endif

    void                    screen_requests_init(screen_requests_t *q);

    /* *dropped is filled only when SCREEN_REQUEST_DROPPED_OLDEST is returned (it may be NULL). */
    screen_request_result_t screen_requests_push(screen_requests_t *q, screen_request_t req, screen_request_t *dropped);

    /* The oldest waiting request, false when none waits. A true answer makes the queue busy until screen_requests_done(). */
    bool                    screen_requests_pop(screen_requests_t *q, screen_request_t *req);
    void                    screen_requests_done(screen_requests_t *q);

    uint8_t                 screen_requests_waiting(const screen_requests_t *q);
    bool                    screen_requests_idle(const screen_requests_t *q);

#ifdef __cplusplus
}
#endif
#endif
