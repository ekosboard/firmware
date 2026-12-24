#ifndef CFG_TIME_BODY_H
#define CFG_TIME_BODY_H

/* The body of POST /api/system/config/time and the answer of GET and POST, without any ESP-IDF call (cJSON only), so that
 * gcc on the host tests them (tests/host/run.sh). cfg_time.c reads the request, calls clock_source and sends the answer. */

#include "clock_source_core.h"
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

    /* buf: the body, NUL-terminated, len bytes before the NUL. True: *epoch is the number of seconds since 1970 asked for,
     * inside [CLOCK_EPOCH_MIN, CLOCK_EPOCH_MAX). False: *why is the plain-text message of the 400 (a static string);
     * *epoch is untouched. Keys other than `epoch` are ignored. A body that is not one flat JSON object is refused: the
     * parser of cJSON recurses once per nesting level and a deep body overflows the small stack of the HTTP task (see
     * "Known issues" in CLAUDE.md). `epoch` must be a JSON number: a string, and a value in milliseconds, are refused. */
    bool cfg_time_body_parse(const char *buf, size_t len, double *epoch, const char **why);

    /* The JSON text of GET (applied NULL) and of POST (applied points to the answer): {"source", "epoch", "age_s"[, "applied"]},
     * epoch and age_s absent when the board cannot say. malloc'd, to free(); NULL when there is no memory. */
    char *cfg_time_body_print(const clock_info_t *info, const bool *applied);

#ifdef __cplusplus
}
#endif

#endif
