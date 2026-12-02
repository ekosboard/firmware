#ifndef HTTP_AUTH_POLICY_H
#define HTTP_AUTH_POLICY_H

/* The decision of the access control that needs no ESP-IDF call: which operation is exempt from the
 * Bearer token. Kept free of any ESP-IDF header so that it can be tested on the host (gcc, see the notes
 * of the change).
 *
 * The rule is per route AND per method: an operation that is not in the table needs the token.
 * http_auth.c applies it (http_auth_guard()). */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    HTTP_AUTH_METHOD_GET,
    HTTP_AUTH_METHOD_POST,
    HTTP_AUTH_METHOD_PUT,
    HTTP_AUTH_METHOD_OTHER,     /* PATCH, DELETE, HEAD, ...: never exempt */
} http_auth_method_t;

typedef enum
{
    HTTP_AUTH_TOKEN_REQUIRED,   /* the default: check_auth() decides (a disabled auth mode lets it through) */
    HTTP_AUTH_OPEN,             /* never needs the token, whatever the auth mode */
} http_auth_policy_t;

/* Policy of one operation. `uri` is req->uri (query string included: the routes are matched on the exact
 * string, so a query string makes the route unknown and the default applies). NULL gives the default. */
http_auth_policy_t http_auth_policy_for(const char *uri, http_auth_method_t method);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /* HTTP_AUTH_POLICY_H */
