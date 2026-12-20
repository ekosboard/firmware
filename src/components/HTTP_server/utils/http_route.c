#include "http_route.h"

#include <string.h>

size_t http_uri_path_len(const char *uri)
{
    if (uri == NULL)
        return 0;
    size_t n = 0;
    while (uri[n] != '\0' && uri[n] != '?' && uri[n] != '#')
        n++;
    return n;
}

bool http_uri_is(const char *uri, const char *route)
{
    if (uri == NULL || route == NULL)
        return false;
    const size_t n = http_uri_path_len(uri);
    return strlen(route) == n && strncmp(uri, route, n) == 0;
}

bool http_uri_has_prefix(const char *uri, const char *prefix)
{
    if (uri == NULL || prefix == NULL)
        return false;
    const size_t n = strlen(prefix);
    return http_uri_path_len(uri) >= n && strncmp(uri, prefix, n) == 0;
}
