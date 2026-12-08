#ifndef HTTPS_REQUEST_H
#define HTTPS_REQUEST_H

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"
#include "esp_http_client.h"
#include "https_url.h"

typedef struct http_header_s {
    const char *key;
    const char *value;
} http_header_t;


#ifdef __cplusplus
extern "C" {
#endif

    /* Performs an HTTPS GET request and retrieves the full response into a dynamically allocated buffer. */
    /* The caller is responsible for freeing the allocated buffer with free(). */
    /* @Parameters: */
    /*     - url: Target URL to send the GET request to. */
    /*     - out_buf: Pointer to a char* that will receive the allocated buffer containing the response body. */
    /*                Must not be NULL. On success, *out_buf will point to a null-terminated string. */
    /*     - out_status: Pointer to an integer where the HTTP status code will be written (can be NULL). */
    /*     - out_len: Pointer to an integer where the number of bytes read will be written (can be NULL). */
    /* @Return: */
    /*     - ESP_OK if the request was successful and the response was read. */
    /*     - ESP_FAIL if the client could not be initialized, request failed, or response could not be read. */
    /*     - ESP_ERR_INVALID_ARG if invalid arguments are provided. */
    /*     - ESP_ERR_NO_MEM if memory allocation fails. */
    esp_err_t https_get_dyn(const char *url, char **out_buf, int *out_status, int *out_len);

    /* Same as https_get_dyn(), with a ceiling on the size of the body and the buffer kept out of the internal RAM. */
    /* @Parameters: */
    /*     - url: Target URL (http:// or https://). */
    /*     - max_len: Largest body accepted, in bytes. A Content-Length above it, or more data than it, is refused. */
    /*     - out_buf: Receives a malloc'd, NUL-terminated copy of the body (free() it). NULL on error. */
    /*     - out_status: HTTP status code (can be NULL). It is set as soon as the headers are read, so it is also */
    /*                   valid when the body is refused. */
    /*     - out_len: Number of bytes of the body (can be NULL). */
    /* The buffer comes from the external RAM when there is one (an HTTPS exchange needs the internal RAM for TLS), */
    /* else from the heap. The body of an error status (401, 429, ...) is not read: *out_buf is NULL then and the */
    /* return value is ESP_OK, the caller looks at *out_status. */
    /* @Return: */
    /*     - ESP_OK: the exchange was completed (look at *out_status). */
    /*     - ESP_ERR_INVALID_ARG: bad arguments. */
    /*     - ESP_ERR_INVALID_SIZE: the body is larger than max_len. */
    /*     - ESP_ERR_NO_MEM: the buffer could not be allocated. */
    /*     - ESP_ERR_INVALID_RESPONSE: the body ended before the announced length. */
    /*     - other: the connection could not be opened or the headers not read (no network, DNS, TLS). */
    esp_err_t https_get_limited(const char *url, size_t max_len, char **out_buf, int *out_status, int *out_len);

    /* Any method, headers and request body, with the ceiling and the buffer of https_get_limited() (which is this call with a */
    /* GET and `Accept: application/json`): for the answer of a CalDAV REPORT, a few hundred KB of XML. */
    /* @Parameters: */
    /*     - method, headers, header_count: as for https_request_raw(). */
    /*     - body, body_len: the request body (NULL and 0 for none), sent in one write. */
    /*     - max_len, out_buf, out_status, out_len: as for https_get_limited(). A 2xx body is read (207 Multi-Status */
    /*       included); any other status leaves *out_buf NULL and the return value ESP_OK. */
    /* The URL and the headers (Authorization) are never logged. */
    esp_err_t https_request_limited(const char *url, esp_http_client_method_t method, const http_header_t *headers,
            size_t header_count, const char *body, size_t body_len, size_t max_len, char **out_buf, int *out_status, int *out_len);

    /* Performs an HTTPS GET request and retrieves the response. */
    /* @Parameters: */
    /*     - url: Target URL to send the GET request to. */
    /*     - out_buf: Pointer to a buffer where the response body will be stored. */
    /*     - max_len: Maximum size of the response buffer (including null terminator). */
    /*     - out_status: Pointer to an integer where the HTTP status code will be written (can be NULL). */
    /*     - out_len: Pointer to an integer where the number of bytes read will be written (can be NULL). */
    /* @Return: */
    /*     - ESP_OK if the request was successful and the response was read. */
    /*     - ESP_FAIL if the client could not be initialized, request failed, or response could not be read. */
    /*     - ESP_ERR_INVALID_ARG if invalid arguments are provided. */
    esp_err_t https_get(const char *url, char *out_buf, size_t max_len, int *out_status, int *out_len);

    /* Performs an HTTPS POST request with a JSON payload and retrieves the response. */
    /* @Parameters: */
    /*     - url: Target URL to send the POST request to. */
    /*     - post_data: Pointer to the POST data (payload) to be sent in the request body. */
    /*     - post_len: Length of the POST data in bytes. */
    /*     - out_buf: Pointer to a buffer where the response body will be stored. */
    /*     - max_len: Maximum size of the response buffer (including null terminator). */
    /*     - out_status: Pointer to an integer where the HTTP status code will be written (can be NULL). */
    /*     - out_len: Pointer to an integer where the number of bytes read will be written (can be NULL). */
    /* @Return: */
    /*     - ESP_OK if the request was successful and the response was read. */
    /*     - ESP_FAIL if the client could not be initialized, request failed, or response could not be read. */
    /*     - ESP_ERR_INVALID_ARG if invalid arguments are provided. */
    esp_err_t https_post(const char *url, const char *post_data, size_t post_len, char *out_buf, size_t max_len, int *out_status, int *out_len);

    /**
     * @brief Generic HTTPS request: custom method, headers, and body.
     *        Response read dynamically (malloc/realloc), handles both the
     *        chunked case (no Content-Length) and the known Content-Length case.
     *
     * @param url           Full URL (https://...)
     * @param method        HTTP method (GET, POST, PROPFIND, REPORT, ...)
     * @param headers       Array of custom headers (can be NULL)
     * @param header_count  Number of headers in the array
     * @param body          Request body (can be NULL if none)
     * @param body_len      Body size (0 if body is NULL)
     * @param out_buf       Dynamically allocated output buffer (to be free()'d by the caller)
     * @param out_status    HTTP status code of the response (can be NULL)
     * @param out_len       Size of the response read (can be NULL)
     */
    esp_err_t https_request_raw(const char *url,
            esp_http_client_method_t method,
            const http_header_t *headers,
            size_t header_count,
            const char *body,
            size_t body_len,
            char **out_buf,
            int *out_status,
            int *out_len);


    /**
     * @brief GET request that keeps only the HTTP status code (http:// or https://).
     *
     *        The response body is not read: the connection is closed once the status line and the headers
     *        are in. Redirections are not followed (a 3xx is reported as it is). The URL is checked before
     *        the client sees it, because the client prints a URL it cannot parse, and a URL can carry a
     *        token: neither this function nor its caller ever logs it (only the host given by https_url_host() may be).
     *
     * @param url         Absolute URL, http:// or https://, at most HTTPS_URL_MAX_LEN bytes, no space or
     *                    control character (percent-encode them).
     * @param timeout_ms  Timeout of each step (connection, sending, waiting for the answer). The whole
     *                    request can take about twice as long. A name that has to be resolved is not covered.
     * @param out_status  HTTP status code (can be NULL); -1 when no answer was received.
     * @return ESP_OK when an answer was received (whatever its code), ESP_ERR_INVALID_ARG for a refused
     *         URL, another error when the connection or the answer failed.
     */
    esp_err_t https_get_status(const char *url, int timeout_ms, int *out_status);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif
