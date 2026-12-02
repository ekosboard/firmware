#ifndef HTTP_AUTH_POLICY_H
#define HTTP_AUTH_POLICY_H

/* The decisions of the access control that need no ESP-IDF call: which operation is exempt from the
 * Bearer token, and whether a connection comes from the setup access point. Kept free of any ESP-IDF
 * header so that it can be tested on the host (gcc, see the notes of the change).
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
    HTTP_AUTH_OPEN_ON_SETUP_AP, /* needs no token when the request comes in on the open setup access point;
                                 * anywhere else, as HTTP_AUTH_TOKEN_REQUIRED */
} http_auth_policy_t;

/* Policy of one operation. `uri` is req->uri (query string included: the routes are matched on the exact
 * string, so a query string makes the route unknown and the default applies). NULL gives the default. */
http_auth_policy_t http_auth_policy_for(const char *uri, http_auth_method_t method);

/* The IPv4 address held by an IPv4-mapped IPv6 address (::ffff:a.b.c.d, 16 bytes). The HTTP server listens
 * on an IPv6 socket when CONFIG_LWIP_IPV6 is set, so an IPv4 client shows up this way. `*ip4` gets the four
 * bytes as they are on the wire (same layout as sockaddr_in.sin_addr.s_addr). False for any other address. */
bool http_auth_ip4_from_v6_mapped(const uint8_t addr16[16], uint32_t *ip4);

/* True when a connection was accepted by the setup access point: the board end is the address of the access
 * point (`local == ap_ip`) and the client is another host of its subnet. All values are in network byte
 * order; `ap_ip` 0 (no access point) gives false. */
bool http_auth_addr_on_setup_ap(uint32_t local, uint32_t peer, uint32_t ap_ip, uint32_t ap_mask);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /* HTTP_AUTH_POLICY_H */
