#include "http_auth_policy.h"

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
    /* Setup: no token on the setup access point (the user has the board in hand: its password is on the
     * screen). Elsewhere the token is needed, unless the auth mode is disabled (check_auth() lets that
     * through, so a board reset from its two switches, which disables it, can be set up again). */
    { "/api/system/wifi/credentials",   HTTP_AUTH_METHOD_POST, HTTP_AUTH_OPEN_ON_SETUP_AP },
    { "/api/system/wifi/connect",       HTTP_AUTH_METHOD_PUT,  HTTP_AUTH_OPEN_ON_SETUP_AP },
};

http_auth_policy_t http_auth_policy_for(const char *uri, http_auth_method_t method)
{
    if (uri == NULL)
        return HTTP_AUTH_TOKEN_REQUIRED;

    for (size_t i = 0; i < sizeof(rules) / sizeof(rules[0]); i++)
    {
        if (rules[i].method == method && strcmp(rules[i].uri, uri) == 0)
            return rules[i].policy;
    }
    return HTTP_AUTH_TOKEN_REQUIRED;
}

bool http_auth_ip4_from_v6_mapped(const uint8_t addr16[16], uint32_t *ip4)
{
    static const uint8_t prefix[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff };

    if (addr16 == NULL || ip4 == NULL || memcmp(addr16, prefix, sizeof(prefix)) != 0)
        return false;
    memcpy(ip4, addr16 + 12, sizeof(*ip4));
    return true;
}

bool http_auth_addr_on_setup_ap(uint32_t local, uint32_t peer, uint32_t ap_ip, uint32_t ap_mask)
{
    if (ap_ip == 0 || ap_mask == 0)
        return false;
    if (local != ap_ip)
        return false;           /* the client did not call the address of the access point */
    if (peer == ap_ip)
        return false;           /* the board talking to itself */
    return (peer & ap_mask) == (ap_ip & ap_mask);
}
