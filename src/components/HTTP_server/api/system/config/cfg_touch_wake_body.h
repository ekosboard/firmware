#ifndef CFG_TOUCH_WAKE_BODY_H
#define CFG_TOUCH_WAKE_BODY_H

/* The body of POST /api/system/config/touch-wake and the answer of GET and POST (API 0.11.0), without any ESP-IDF call (cJSON, the
 * depth bound of json_limits.c and the pure part of the touch_wake component), so that gcc on the host tests them (tests/host/run.sh).
 * cfg_touch_wake.c reads the request, calls the store and sends the answer. */

#include <stdbool.h>
#include <stddef.h>

#include "touch_wake.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What a POST carries: `enabled` and/or `ranges`, each only when it was sent. */
typedef struct {
    bool                has_enabled;
    bool                enabled;
    bool                has_ranges;
    uint8_t             count;
    touch_wake_range_t  ranges[TOUCH_WAKE_MAX_RANGES];
} touch_wake_request_t;

/* The plain text of the 400 is written to `why` (at most `why_cap` bytes with the NUL; 96 is enough). */
#define CFG_TOUCH_WAKE_WHY_MAX  96

/* buf: the body, NUL-terminated. True: *req is what was asked for (nothing else is checked here: see _apply). False: why says why
 * (*req is untouched). A body that is not an object, or nested more than JSON_DEPTH_MAX levels (cJSON recurses once per level on the
 * 4096 bytes stack of the HTTP task), is "Invalid JSON". Keys that are not `enabled`, `ranges`, and in a range `start`, `end`, `days`
 * are ignored. In a message a range is counted from 1, as the app shows it. */
bool cfg_touch_wake_body_parse(const char *buf, touch_wake_request_t *req, char *why, size_t why_cap);

/* The setting after the request: `stored` with `enabled` and/or the list replaced. False (why filled, *out untouched) when the
 * result would be on with no range, or when it asks to switch on a board where `available` is false. */
bool cfg_touch_wake_apply(const touch_wake_cfg_t *stored, const touch_wake_request_t *req, bool available,
                          touch_wake_cfg_t *out, char *why, size_t why_cap);

/* The JSON text of GET and of the 200 of POST: {"available","enabled","ranges":[{"start","end"[,"days"]}],"max_ranges"[,"active"
 * [,"inactive_reason"]]}. `active` only when available; `inactive_reason` only when enabled, available and not active. `days` in week
 * order, absent when the range has none. malloc'd, to free(); NULL when there is no memory. */
char *cfg_touch_wake_body_print(const touch_wake_cfg_t *cfg, bool available, const touch_wake_decision_t *decision);

#ifdef __cplusplus
}
#endif

#endif /* CFG_TOUCH_WAKE_BODY_H */
