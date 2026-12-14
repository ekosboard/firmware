#ifndef OTA_SESSION_H
#define OTA_SESSION_H

/* The bookkeeping of an OTA session, with no ESP-IDF call (host test: components/ota/tests/host).
 *
 * ota_context.c owns the flash side (esp_ota_begin / write / end / abort) and calls these functions, under its
 * mutex, to know what state the session is in and why it ended. The rules kept here:
 *   - a session is open from an accepted start to a commit, a failure or an abort;
 *   - a session that has received no byte for OTA_SESSION_STALE_MS is over (OTA_FAIL_TIMEOUT): the caller must
 *     release the flash handle when ota_session_expire() says so;
 *   - every failure closes the session, so that a new start is always possible, and is remembered
 *     (ota_session_t.failure) until the next accepted start. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 60 s, not less: the app in store review pauses up to 15 s per piece timeout and retries several pieces, so a few
 * lost pieces on a bad Wi-Fi pass 30 s of silence and the upload must still resume. */
#define OTA_SESSION_STALE_MS    60000
#define OTA_SESSION_ID_LEN      33

typedef enum {
    OTA_FAIL_NONE = 0,
    OTA_FAIL_TIMEOUT,           /* no byte for OTA_SESSION_STALE_MS, the board gave the session up */
    OTA_FAIL_WRITE_ERROR,       /* a chunk with the right offset could not be written */
    OTA_FAIL_COMMIT_REFUSED,    /* esp_ota_end() or esp_ota_set_boot_partition() refused */
    OTA_FAIL_ABORTED,           /* the client called the abort route */
} ota_failure_t;

typedef struct {
    bool            in_progress;
    bool            committed;          /* the last session ended with the boot partition set */
    size_t          offset;             /* bytes written so far */
    size_t          total;              /* 0 if unknown */
    int64_t         last_activity_ms;   /* time of the start or of the last data written */
    char            session_id[OTA_SESSION_ID_LEN];
    uint32_t        session_seq;        /* incremented at every start accepted */
    uint32_t        failure_seq;        /* incremented every time a session ends in failure */
    ota_failure_t   failure;            /* cause of the last failure, NONE after an accepted start (what ota/status says) */
    ota_failure_t   last_failure;       /* the same, never cleared: the screen task polls every 500 ms and an abort followed at
                                         * once by a start must still be seen as an abort (seen on the board, 2026-12-04) */
} ota_session_t;

void ota_session_init(ota_session_t *s);

/* The code the API sends in the `error` field of ota/status ("TIMEOUT", ...), NULL for OTA_FAIL_NONE. */
const char *ota_failure_code(ota_failure_t failure);

/* Time since the start or the last byte, 0 when no session is open. */
uint32_t ota_session_idle_ms(const ota_session_t *s, int64_t now_ms);

/* Closes the session if it is open and idle for OTA_SESSION_STALE_MS: records OTA_FAIL_TIMEOUT and returns true,
 * and the caller releases the flash handle. Returns false when there is nothing to do. */
bool ota_session_expire(ota_session_t *s, int64_t now_ms);

/* A start is possible: no session is open (call ota_session_expire() first). */
bool ota_session_can_start(const ota_session_t *s);

/* The start was accepted (the flash is erased and ready): opens the session, clears the last failure. */
void ota_session_opened(ota_session_t *s, int64_t now_ms, size_t total, const char *session_id);

/* A chunk may be written only if a session is open and `offset` is the one expected. */
bool ota_session_offset_ok(const ota_session_t *s, size_t offset);

/* `len` bytes were written. */
void ota_session_wrote(ota_session_t *s, size_t len, int64_t now_ms);

/* The session ends in failure `why` (never OTA_FAIL_NONE): closed, offset and size back to 0. Returns false and
 * changes nothing when no session is open. */
bool ota_session_failed(ota_session_t *s, ota_failure_t why);

/* The image is committed and the boot partition set. */
void ota_session_committed(ota_session_t *s);

#endif
