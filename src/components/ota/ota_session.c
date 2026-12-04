#include "ota_session.h"

#include <string.h>

void ota_session_init(ota_session_t *s)
{
    memset(s, 0, sizeof(*s));
}

const char *ota_failure_code(ota_failure_t failure)
{
    switch (failure)
    {
        case OTA_FAIL_TIMEOUT:          return "TIMEOUT";
        case OTA_FAIL_WRITE_ERROR:      return "WRITE_ERROR";
        case OTA_FAIL_COMMIT_REFUSED:   return "COMMIT_REFUSED";
        case OTA_FAIL_ABORTED:          return "ABORTED";
        case OTA_FAIL_NONE:
        default:                        return NULL;
    }
}

uint32_t ota_session_idle_ms(const ota_session_t *s, int64_t now_ms)
{
    if (!s->in_progress || now_ms <= s->last_activity_ms)
        return 0;
    int64_t idle = now_ms - s->last_activity_ms;
    return idle > UINT32_MAX ? UINT32_MAX : (uint32_t)idle;
}

static void close_session(ota_session_t *s)
{
    s->in_progress = false;
    s->offset = 0;
    s->total = 0;
    s->session_id[0] = '\0';
}

bool ota_session_failed(ota_session_t *s, ota_failure_t why)
{
    if (!s->in_progress || why == OTA_FAIL_NONE)
        return false;
    close_session(s);
    s->failure = why;
    s->last_failure = why;
    s->failure_seq++;
    return true;
}

bool ota_session_expire(ota_session_t *s, int64_t now_ms)
{
    if (!s->in_progress || ota_session_idle_ms(s, now_ms) < OTA_SESSION_STALE_MS)
        return false;
    return ota_session_failed(s, OTA_FAIL_TIMEOUT);
}

bool ota_session_can_start(const ota_session_t *s)
{
    return !s->in_progress;
}

void ota_session_opened(ota_session_t *s, int64_t now_ms, size_t total, const char *session_id)
{
    s->in_progress = true;
    s->committed = false;
    s->offset = 0;
    s->total = total;
    s->last_activity_ms = now_ms;
    s->failure = OTA_FAIL_NONE;
    s->session_seq++;
    if (session_id)
    {
        strncpy(s->session_id, session_id, sizeof(s->session_id) - 1);
        s->session_id[sizeof(s->session_id) - 1] = '\0';
    }
    else
    {
        s->session_id[0] = '\0';
    }
}

bool ota_session_offset_ok(const ota_session_t *s, size_t offset)
{
    return s->in_progress && offset == s->offset;
}

void ota_session_wrote(ota_session_t *s, size_t len, int64_t now_ms)
{
    s->offset += len;
    s->last_activity_ms = now_ms;
}

void ota_session_committed(ota_session_t *s)
{
    /* the offset and the size stay for ota/status until the restart, as before */
    s->in_progress = false;
    s->committed = true;
}
