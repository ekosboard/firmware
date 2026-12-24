#ifndef JSON_LIMITS_H
#define JSON_LIMITS_H

/* Bound on the nesting of the JSON bodies the HTTP server parses, without any ESP-IDF call (cJSON only) so that gcc on
 * the host tests it (tests/host/run.sh).
 *
 * Why: cJSON_Parse() and cJSON_Delete() recurse once per level of nesting, whatever the limit of the library
 * (CONFIG_CJSON_NESTING_LIMIT is 1000), on the stack of the HTTP task, which is 4096 bytes (HTTPD_DEFAULT_CONFIG). On the
 * Xtensa build parse_value() and parse_array() or parse_object() take 32 bytes of frame each, so 64 bytes per level, and
 * the task has about 3 000 bytes left when a handler parses: a body of 50 to 60 nested brackets overflows it, and the
 * panic often comes later, in the scheduler, far from the handler (the audit of 2026-11-06 saw it at 50, 200 and 400
 * levels on PUT /api/ui/widgets and at 900 on ota/start, screens/active and screens/schedule).
 * The real bodies are 1 level deep (an object), 2 (the schedule) or 3 (PUT /api/ui/widgets: an array of widgets, each
 * with a `pos`, `size`, `config` or `update_schedule` object). JSON_DEPTH_MAX is 16: 5 times the deepest real body, and
 * 16 levels cost 1 024 bytes to parse and 512 to delete, a third of what is left. */

#include <stdbool.h>
#include <stddef.h>

#include "cJSON.h"

#ifdef __cplusplus
extern "C" {
#endif

#define JSON_DEPTH_MAX  16

    /* True when `text` (NUL-terminated) never has more than `max_depth` arrays and objects open at once, strings aside
     * (brackets inside a string do not count, an escaped quote does not end it). The scan only reads, never recurses.
     * A body that is not JSON may give any answer: cJSON refuses it anyway. NULL gives false. */
    bool    json_depth_within(const char *text, int max_depth);

    /* cJSON_Parse() of a body that json_depth_within(text, JSON_DEPTH_MAX) accepts; NULL when it is deeper (nothing is
     * parsed), when it is not JSON, or when there is no memory. Same result as cJSON_Parse() otherwise (a text after the
     * value is ignored, like before). */
    cJSON  *json_parse_limited(const char *text);

    /* The text of `item` when it is a JSON string, NULL when `item` is NULL (key absent) or of any other type (a number, a
     * boolean, null, an array, an object: its valuestring is NULL or not a string, and using it crashes the board). */
    const char *json_get_string(const cJSON *item);

#ifdef __cplusplus
}
#endif

#endif /* JSON_LIMITS_H */
