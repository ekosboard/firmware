#ifndef HTTP_BODY_H
#define HTTP_BODY_H

/* Reading the body of a request without letting a bad client hold the server, without any ESP-IDF call so that gcc on the host
 * tests it (tests/host/run.sh).
 *
 * The HTTP server of the board is ONE task: while a handler waits for the body of a request, no other client is served. The
 * socket has a receive timeout of 5 s (recv_wait_timeout of HTTPD_DEFAULT_CONFIG), and httpd_req_recv() then returns
 * HTTPD_SOCK_ERR_TIMEOUT. The loops of the handlers used to start again on every timeout, for ever: a client that announced
 * `Content-Length: 100` and sent 10 bytes held the whole server until it closed its socket (audit of 2026-11-06, case H12).
 * http_body_read() gives up after HTTP_BODY_TIMEOUTS_MAX timeouts in a row, or when the whole body takes longer than
 * HTTP_BODY_DEADLINE_MS (a client that sends one byte every 4 s never times out twice in a row). */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* What a recv callback returns for "nothing came within the socket timeout" (the value of HTTPD_SOCK_ERR_TIMEOUT, checked at
 * build time in read_http_request_content.c). A positive value is a number of bytes; 0 or any other negative one is a closed
 * or broken connection. */
#define HTTP_BODY_RECV_TIMEOUT      (-3)

/* Timeouts in a row after which the body is given up: 3 x 5 s = 15 s without one byte. A client on the same LAN that has
 * something to send sends it within milliseconds; a retransmission after a lost packet takes about a second. */
#define HTTP_BODY_TIMEOUTS_MAX      3

/* The whole body, from the first read: 30 s. The biggest body (PUT /api/ui/widgets, at most HTTP_BODY_MAX_WIDGETS) is sent in
 * well under a second on the LAN. */
#define HTTP_BODY_DEADLINE_MS       30000

/* Largest body each route that reads its whole body accepts (read_http_request_content()). More is refused with 400 before
 * anything is allocated; before this the length was whatever the client announced (a body of 8 MB was read into PSRAM).
 *  - Wi-Fi credentials, Wi-Fi switch: {"ssid":<= 32 bytes>,"password":<= 64 bytes>}; even with every character written as a
 *    \uXXXX escape that is 6 x (32 + 64) + 40 = 616 bytes.
 *  - ota/start: {"size":N,"session_id":"app-..."}, about 60 bytes; PATCH device-info: a name of 31 bytes and a host name.
 *  - PUT /api/ui/widgets: the widgets of one screen. The widest widget is json_value with all its settings full (4 urls of 255
 *    bytes, an authorization of 1024, labels, paths, units: about 3.3 KB), a calendar is under 1 KB; a screen of 4 widgets as
 *    big as the biggest is about 13 KB, so 32 KB is 2.5 times that. The body is a copy in PSRAM and the parsed tree is made of
 *    small blocks of internal RAM: more would only starve the board. */
#define HTTP_BODY_MAX_SMALL         1024
#define HTTP_BODY_MAX_WIDGETS       (32 * 1024)
/*  - POST touch-wake: 8 ranges {"start":"22:00","end":"02:00","days":["mon","tue","wed","thu","fri","sat","sun"]} are 691 bytes written
 *    compact (what the app sends), 1535 with an indentation of 2 spaces; with 4 spaces the same list is 2245 bytes and is refused
 *    (seen on the board, 2026-12-23). */
#define HTTP_BODY_MAX_TOUCH_WAKE    2048

typedef enum
{
    HTTP_BODY_OK,
    HTTP_BODY_TIMED_OUT,        /* HTTP_BODY_TIMEOUTS_MAX timeouts in a row, or HTTP_BODY_DEADLINE_MS spent */
    HTTP_BODY_BROKEN,           /* the connection closed or failed before the whole body came */
} http_body_result_t;

typedef int     (*http_body_recv_fn)(void *ctx, char *buf, size_t len);
typedef int64_t (*http_body_now_ms_fn)(void *ctx);

/* Reads exactly `len` bytes into `dst` (len 0 is OK at once). Each call of `recv` asks for the bytes still missing. The count of
 * timeouts in a row starts again at every byte received; the deadline does not. `now_ms` is any clock in milliseconds. */
http_body_result_t http_body_read(http_body_recv_fn recv, http_body_now_ms_fn now_ms, void *ctx, char *dst, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* HTTP_BODY_H */
