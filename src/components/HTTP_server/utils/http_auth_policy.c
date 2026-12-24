#include "http_auth_policy.h"
#include "http_route.h"

#include <string.h>

typedef struct
{
    const char *uri;
    http_auth_method_t method;
    http_auth_policy_t policy;
} route_rule_t;

/* Every operation that is not listed here needs the token (default deny). A new route is protected without
 * anyone having to remember it; to exempt one, add it here AND to `security` in api/openapi.yaml. */
static const route_rule_t rules[] = {
    /* Always open: what the app needs before it has a token ("Find my EKOS") and the Wi-Fi list of the
     * setup wizard. Only GET: PATCH on device-info renames the board and needs the token. */
    { "/api/system/config/ping",        HTTP_AUTH_METHOD_GET,  HTTP_AUTH_OPEN },
    { "/api/system/config/device-info", HTTP_AUTH_METHOD_GET,  HTTP_AUTH_OPEN },
    { "/api/system/wifi/scan",          HTTP_AUTH_METHOD_GET,  HTTP_AUTH_OPEN },
};

http_auth_policy_t http_auth_policy_for(const char *uri, http_auth_method_t method)
{
    if (uri == NULL)
        return HTTP_AUTH_TOKEN_REQUIRED;

    for (size_t i = 0; i < sizeof(rules) / sizeof(rules[0]); i++)
    {
        if (rules[i].method == method && http_uri_is(uri, rules[i].uri))
            return rules[i].policy;
    }
    return HTTP_AUTH_TOKEN_REQUIRED;
}
