#include "screen_requests.h"
#include <string.h>

void screen_requests_init(screen_requests_t *q)
{
    memset(q, 0, sizeof(*q));
}

screen_request_result_t screen_requests_push(screen_requests_t *q, screen_request_t req, screen_request_t *dropped)
{
    q->pushed++;

    if (q->count > 0)
    {
        const screen_request_t *last = &q->items[(q->head + q->count - 1) % SCREEN_REQUESTS_MAX];
        if (last->action == req.action && last->screen_id == req.screen_id)
        {
            q->merged++;
            return SCREEN_REQUEST_MERGED;
        }
    }

    screen_request_result_t result = SCREEN_REQUEST_QUEUED;
    if (q->count == SCREEN_REQUESTS_MAX)
    {
        if (dropped != NULL)
            *dropped = q->items[q->head];
        q->head = (uint8_t)((q->head + 1) % SCREEN_REQUESTS_MAX);
        q->count--;
        q->dropped++;
        result = SCREEN_REQUEST_DROPPED_OLDEST;
    }

    q->items[(q->head + q->count) % SCREEN_REQUESTS_MAX] = req;
    q->count++;
    return result;
}

bool screen_requests_pop(screen_requests_t *q, screen_request_t *req)
{
    if (q->count == 0)
        return false;

    *req = q->items[q->head];
    q->head = (uint8_t)((q->head + 1) % SCREEN_REQUESTS_MAX);
    q->count--;
    q->busy = true;
    return true;
}

void screen_requests_done(screen_requests_t *q)
{
    q->busy = false;
}

uint8_t screen_requests_waiting(const screen_requests_t *q)
{
    return q->count;
}

bool screen_requests_idle(const screen_requests_t *q)
{
    return q->count == 0 && !q->busy;
}
