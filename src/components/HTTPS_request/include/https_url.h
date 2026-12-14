#ifndef HTTPS_URL_H
#define HTTPS_URL_H

/* Checks on a URL that comes from a user setting. No ESP-IDF call: checked on the host (test_https_url.c).
 * A URL can carry a token (a webhook): it is never logged; only the host may be (https_url_host). */

#include <stdbool.h>
#include <stddef.h>

/* Longest URL accepted, in bytes (without the terminating NUL). */
#define HTTPS_URL_MAX_LEN   255

#ifdef __cplusplus
extern "C" {
#endif

    /**
     * @brief Checks a URL before it is given to the HTTP client.
     *
     * Accepted: scheme http or https (any case), a host (a name, an IPv4 address or a [IPv6] address), an
     * optional port 1 to 65535, an optional path, query and fragment, optional user information. Refused:
     * more than HTTPS_URL_MAX_LEN bytes, any space, control, non-ASCII or unsafe character (` " < > \ ^ { | }`;
     * the user percent-encodes them), an empty host, a bad port.
     */
    bool https_url_is_valid(const char *url);

    /**
     * @brief Copies the host of a URL (no user information, no port, no path or query) into out, at most
     *        out_size - 1 bytes. Works on a URL that https_url_is_valid() accepts.
     * @return true when a host was found and it fits.
     */
    bool https_url_host(const char *url, char *out, size_t out_size);

#ifdef __cplusplus
}
#endif

#endif
