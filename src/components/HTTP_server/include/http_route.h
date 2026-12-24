#ifndef HTTP_ROUTE_H
#define HTTP_ROUTE_H

/* Which route a request URI names, without any ESP-IDF call so that gcc on the host tests it (tests/host/run.sh).
 *
 * req->uri is the whole request target, query string included (`/api/system/config/ping?x=1`). The dispatchers used to compare
 * it to the route with strcmp(), so a query string made a known route unknown: 404 or 501, and with authentication enabled 401
 * even on the three routes that are open. The server itself already matches the path alone (httpd_find_uri_handler() is given
 * the path field of the parser, which stops at '?' or '#'); these helpers do the same for the dispatchers and for the access
 * table (http_auth_policy.c), so that both read the same route. Only the path counts: a route that reads its query string
 * (`layout?screen=1`, `PUT widgets?screen=1`) reads it with httpd_req_get_url_query_str(). */

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

    /* Length of the path of `uri`: up to the first '?' or '#', or the whole string. NULL gives 0. */
    size_t  http_uri_path_len(const char *uri);

    /* True when the path of `uri` is exactly `route`. NULL on either side gives false. */
    bool    http_uri_is(const char *uri, const char *route);

    /* True when the path of `uri` starts with `prefix` (a path that is `prefix` itself is a match). NULL gives false. */
    bool    http_uri_has_prefix(const char *uri, const char *prefix);

#ifdef __cplusplus
}
#endif

#endif /* HTTP_ROUTE_H */
