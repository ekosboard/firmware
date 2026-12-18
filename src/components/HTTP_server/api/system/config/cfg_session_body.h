#ifndef CFG_SESSION_BODY_H
#define CFG_SESSION_BODY_H

/* The body of POST /api/system/config/session, read and checked without any ESP-IDF call (cJSON only), so that gcc on
 * the host tests it (tests/host/run.sh). cfg_session.c sends the answer. */

#include "config_session.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

    /* buf: the body, NUL-terminated, len bytes before the NUL. True: *out is the requested display. False: *why is the
     * plain-text message of the 400 (a static string); *out is untouched. Keys other than `display` are ignored.
     * A body that is not one flat JSON object is refused: the parser of cJSON recurses once per nesting level and a
     * deep body overflows the small stack of the HTTP task (see "Known issues" in CLAUDE.md). */
    bool cfg_session_body_parse(const char *buf, size_t len, config_session_display_t *out, const char **why);

#ifdef __cplusplus
}
#endif

#endif
