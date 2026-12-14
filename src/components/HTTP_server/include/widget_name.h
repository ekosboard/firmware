#ifndef WIDGET_NAME_H
#define WIDGET_NAME_H

/* Check of the `{name}` of GET /api/ui/widgets/{name}, which becomes a file name under template/.
 * No ESP-IDF header: tested on the host. */

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WIDGET_TEMPLATE_NAME_MAX_LEN 63

/* True for a plain file name: 1 to WIDGET_TEMPLATE_NAME_MAX_LEN characters among letters, digits, '_', '-'
 * and '.', where a '.' stands between two other characters (no "..", no leading or trailing '.').
 * So no '/', no '\\', no '?' (query string), no '%', no space. NULL and "" are false. */
bool widget_template_name_is_valid(const char *name);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /* WIDGET_NAME_H */
