#include "https_url.h"

#include <ctype.h>
#include <string.h>

/* Characters allowed in a URL: unreserved and reserved characters of RFC 3986 and '%'. */
static bool url_char_ok(unsigned char c)
{
    if (c <= 0x20 || c >= 0x7f)
        return false;
    return strchr("\"<>\\^`{|}", c) == NULL;
}

static bool scheme_len(const char *url, size_t *len)
{
    if (strncasecmp(url, "http://", 7) == 0)
        *len = 7;
    else if (strncasecmp(url, "https://", 8) == 0)
        *len = 8;
    else
        return false;
    return true;
}

/* Finds the authority part of a URL: [userinfo@]host[:port]. Sets the bounds of the host (brackets
 * excluded for an IPv6 address) and of the port text. Returns false when the structure is wrong. */
static bool split_authority(const char *url, const char **host, size_t *host_len, const char **port, size_t *port_len)
{
    size_t skip;
    if (!scheme_len(url, &skip))
        return false;

    const char *auth = url + skip;
    size_t auth_len = strcspn(auth, "/?#");
    const char *end = auth + auth_len;

    const char *at = NULL;
    for (const char *p = auth; p < end; p++)
        if (*p == '@')
            at = p;                         /* the last '@' ends the user information */
    const char *h = at ? at + 1 : auth;

    const char *colon = NULL;
    if (h < end && *h == '[')
    {
        const char *close = memchr(h, ']', (size_t)(end - h));
        if (!close)
            return false;
        *host = h + 1;
        *host_len = (size_t)(close - h - 1);
        if (close + 1 < end)
        {
            if (close[1] != ':')
                return false;
            colon = close + 1;
        }
    }
    else
    {
        for (const char *p = h; p < end; p++)
            if (*p == ':')
            {
                colon = p;
                break;
            }
        *host = h;
        *host_len = (size_t)((colon ? colon : end) - h);
    }

    *port = colon ? colon + 1 : NULL;
    *port_len = colon ? (size_t)(end - colon - 1) : 0;
    return true;
}

bool https_url_is_valid(const char *url)
{
    if (!url)
        return false;

    size_t len = strlen(url);
    if (len == 0 || len > HTTPS_URL_MAX_LEN)
        return false;
    for (size_t i = 0; i < len; i++)
        if (!url_char_ok((unsigned char)url[i]))
            return false;

    const char *host, *port;
    size_t host_len, port_len;
    if (!split_authority(url, &host, &host_len, &port, &port_len) || host_len == 0)
        return false;

    if (port)
    {
        if (port_len == 0 || port_len > 5)
            return false;
        unsigned value = 0;
        for (size_t i = 0; i < port_len; i++)
        {
            if (!isdigit((unsigned char)port[i]))
                return false;
            value = value * 10 + (unsigned)(port[i] - '0');
        }
        if (value < 1 || value > 65535)
            return false;
    }
    return true;
}

bool https_url_host(const char *url, char *out, size_t out_size)
{
    if (!url || !out || out_size == 0)
        return false;
    out[0] = '\0';

    const char *host, *port;
    size_t host_len, port_len;
    if (!split_authority(url, &host, &host_len, &port, &port_len) || host_len == 0 || host_len >= out_size)
        return false;

    memcpy(out, host, host_len);
    out[host_len] = '\0';
    return true;
}
