#ifndef JSON_VALUE_LOGIC_H
#define JSON_VALUE_LOGIC_H

/* What the json_value widget decides outside LVGL and outside the network, so that it can be tested on the host
 * (tests/host/run-json.sh): the settings and the plan of the requests, the text of a value (number, text, boolean), the
 * state of a line and the words that say it, and the sizes of the layout. No ESP-IDF call.
 *
 * Settings of the widget (littlefs/template/json_value.json), for each line k = 1 to 4: label_k, url_k (a secret: it can
 * carry a token), path_k, unit_k; and for the widget: decimals, authorization (a secret).
 *   - A line exists when one of its four settings is set; line 1 always exists.
 *   - An empty url_k reuses the address of the line before it; identical addresses are requested once.
 *   - decimals: empty = as the server sends the number (up to 15 significant digits, no trailing zeros); 0 to 6 = that
 *     many decimals, for a number and for a text that is a number (Home Assistant sends its states as texts).
 *   - authorization: sent as it is as the `Authorization` header of every request of the widget.
 * Never invented: a line that cannot say its value says why (jv_state_t), and never shows an older value. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "json_path.h"
#include "https_url.h"

#define JV_LINES            4
#define JV_LABEL_MAX        24          /* bytes of a label kept (cut on a character) */
#define JV_UNIT_MAX         8
#define JV_PATH_MAX         120
#define JV_AUTH_MAX         1024        /* a Home Assistant token is about 190 characters */
#define JV_TEXT_MAX         48          /* bytes of what a line shows, with its NUL: a value, or the words of a state */
#define JV_VALUE_SHOWN      40          /* bytes of a text value shown; more is cut with "..." */
#define JV_DECIMALS_MAX     6
#define JV_BODY_MAX         (64u * 1024u)       /* an answer above this is refused: "Response too large" */
#define JV_TLS_INTERNAL_MIN 56000u      /* internal RAM a TLS session needs (same figure as the calendar widgets) */

typedef enum {
    JV_OK = 0,
    JV_NO_DATA,                         /* nothing read yet */
    JV_NO_ADDRESS,                      /* the line has no address, and none before it to reuse */
    JV_BAD_ADDRESS,                     /* not an http(s) address, or with a blank or a control character */
    JV_BAD_PATH,                        /* the path is not in the syntax */
    JV_BAD_AUTH,                        /* the authorization setting is too long or has a control character */
    JV_NO_NETWORK,                      /* the board is not on a network */
    JV_NO_ANSWER,                       /* on the network, but the server did not answer (closed port, name, timeout, TLS) */
    JV_HTTP,                            /* the server answered something else than 2xx: the code is kept */
    JV_NOT_JSON,
    JV_PATH_NOT_FOUND,
    JV_TOO_LARGE,
    JV_NO_VALUE,                        /* null, or an empty text */
    JV_NOT_A_VALUE,                     /* an object, an array, or a number the board cannot read */
    JV_TOO_DEEP,
    JV_NO_MEMORY,
} jv_state_t;

typedef struct {
    bool        active;                 /* shown */
    jv_state_t  state;                  /* JV_OK: ready to read; else what the settings say */
    char        label[JV_LABEL_MAX + 1];
    char        unit[JV_UNIT_MAX + 1];
    char        path[JV_PATH_MAX + 1];
    jp_path_t   steps;                  /* the keys point into `path` */
    int         url_index;              /* in jv_plan_t.url, or -1 */
} jv_line_t;

typedef struct {
    int         decimals;               /* -1: as the server sends it */
    bool        decimals_bad;           /* the setting is not 0 to 6: automatic was used (the widget logs it once) */
    uint8_t     active;                 /* lines shown */
    jv_line_t   line[JV_LINES];
    uint8_t     url_count;              /* distinct addresses: the requests to make */
    char        url[JV_LINES][HTTPS_URL_MAX_LEN + 1];
    char        authorization[JV_AUTH_MAX + 1];     /* "" when none */
    bool        auth_bad;
} jv_plan_t;

/* How the HTTP exchange of one address ended, as far as this file needs to know (the widget maps the ESP-IDF error). */
typedef enum {
    JV_FETCH_DONE,                      /* the server answered (see the status) */
    JV_FETCH_TOO_BIG,                   /* ESP_ERR_INVALID_SIZE */
    JV_FETCH_NO_MEMORY,                 /* ESP_ERR_NO_MEM */
    JV_FETCH_BAD_ARGS,                  /* ESP_ERR_INVALID_ARG */
    JV_FETCH_FAILED,                    /* the connection or the headers failed */
} jv_fetch_t;

typedef struct {
    uint8_t     value_px;               /* font sizes: 14 16 18 22 24 28 32 48 64 (the widget has them in regular and bold) */
    uint8_t     label_px;
    uint8_t     unit_px;
    uint8_t     message_px;             /* the words of a state, shown where the value goes */
    bool        stacked;                /* label above the value; else label on the left, value (and unit) on the right */
    uint16_t    row_h;                  /* height of a row */
} jv_style_t;

typedef const char *(*jv_setting_fn)(void *ctx, const char *key);

#ifdef __cplusplus
extern "C" {
#endif

    /* Reads the settings through `get` (NULL for an unset key). */
    void jv_plan_build(jv_plan_t *plan, jv_setting_fn get, void *ctx);

    /* The widget has no address at all: nothing to fetch and nothing to say per line. */
    bool jv_plan_no_address(const jv_plan_t *plan);

    /* Erases the secrets of the plan (addresses, authorization) before it is freed. */
    void jv_plan_wipe(jv_plan_t *plan);

    /* The state of the line after an exchange. `link` is whether the station is connected. */
    jv_state_t jv_state_from_fetch(jv_fetch_t f, int http_status, bool link);
    jv_state_t jv_state_from_extract(jp_result_t r);

    /* The words shown for a state. `buf` is used by JV_HTTP ("HTTP 401"); the result is never NULL or empty. */
    const char *jv_state_text(jv_state_t s, int http_status, char *buf, size_t cap);

    /* The text of a value: out (cap >= JV_TEXT_MAX) gets it and JV_OK is returned, or the state and out is "". */
    jv_state_t jv_format(const jp_value_t *v, int decimals, char *out, size_t cap);

    /* The value of a line in an answer: the path reader, then jv_format(). `body` NULL or empty is JV_NOT_JSON. */
    jv_state_t jv_read(const char *body, size_t len, const jv_line_t *line, int decimals, char *out, size_t cap);

    /* The layout for `rows` rows in a box of w x h (the box has 8 px clear on every side, the frame is inside them). */
    jv_style_t jv_style(uint8_t rows, uint16_t w, uint16_t h);

#ifdef __cplusplus
}
#endif

#endif
