#ifndef JSON_VALUE_LOGIC_H
#define JSON_VALUE_LOGIC_H

/* What the json_value widget decides outside LVGL and outside the network, so that it can be tested on the host
 * (tests/host/run-json.sh): the settings and the plan of the requests, the text of a value (number, text, boolean), the
 * state of a line and the words that say it, and the sizes of the layout. No ESP-IDF call.
 *
 * Settings of the widget (littlefs/template/json_value.json), for each line k = 1 to 4: label_k, url_k (a secret: it can
 * carry a token), path_k, unit_k, decimals_k; and for the widget: authorization (a secret). Design: design/SPEC.md 8.10.
 *   - A line exists when one of its four settings is set; line 1 always exists.
 *   - An empty url_k reuses the address of the line before it; identical addresses are requested once.
 *   - decimals_k (0 to 4, the template says 1): that many decimals, for a number and for a text that is a number (Home
 *     Assistant sends its states as texts). Empty = as the server sends the number (up to 15 significant digits, no trailing
 *     zeros). Anything else is ignored (as sent) and logged once. A decimal point, never a separator of thousands.
 *   - authorization: sent as it is as the `Authorization` header of every request of the widget.
 * Never invented: a line that cannot say its value says why (jv_state_t), and never shows an older value. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "json_path.h"
#include "https_url.h"

#define JV_LINES            4
#define JV_LABEL_MAX        40          /* bytes of a label kept (cut on a character); the template says 31 characters */
#define JV_UNIT_MAX         12          /* bytes of a unit; the template says 6 characters */
#define JV_PATH_MAX         120
#define JV_AUTH_MAX         1024        /* a Home Assistant token is about 190 characters */
#define JV_TEXT_MAX         48          /* bytes of what a line shows, with its NUL: a value, or the words of a state */
#define JV_VALUE_SHOWN      40          /* bytes of a text value shown; more is cut with "..." */
#define JV_DECIMALS_MAX     4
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

/* What a row shows in the place of its value (the drawing differs for each). */
typedef enum {
    JV_KIND_PENDING = 0,                /* nothing read yet: "..." */
    JV_KIND_NUMBER,                     /* a number (or a text that is one), with its unit */
    JV_KIND_TEXT,                       /* a text, cut with dots, no unit */
    JV_KIND_BOOL,                       /* "ON" or "OFF" (the text says which), drawn as a pill */
    JV_KIND_ABSENT,                     /* null or an empty text: a dash, no unit. Not an error */
    JV_KIND_ERROR,                      /* the words of a state, with a cross */
} jv_kind_t;

typedef enum { JV_ICON_INFO, JV_ICON_WIFI_OFF, JV_ICON_CLOSE } jv_icon_t;

typedef struct {
    bool        active;                 /* shown */
    int         decimals;               /* -1: as the server sends it */
    jv_state_t  state;                  /* JV_OK: ready to read; else what the settings say */
    char        label[JV_LABEL_MAX + 1];
    char        unit[JV_UNIT_MAX + 1];
    char        path[JV_PATH_MAX + 1];
    jp_path_t   steps;                  /* the keys point into `path` */
    int         url_index;              /* in jv_plan_t.url, or -1 */
} jv_line_t;

typedef struct {
    bool        decimals_bad;           /* a decimals_k is not 0 to 4: as sent was used for it (the widget logs it once) */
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

    /* The text of a value: out (cap >= JV_TEXT_MAX) gets it and JV_OK is returned (kind says what it is), or the state and
     * out is "". JV_NO_VALUE (null, empty text) is not a failure: the row shows a dash. `kind` may be NULL. */
    jv_state_t jv_format(const jp_value_t *v, int decimals, char *out, size_t cap, jv_kind_t *kind);

    /* The value of a line in an answer already parsed (jp_parse): the path reader, then jv_format(). A NULL `doc` is JV_NOT_JSON. */
    jv_state_t jv_read(const jp_doc_t *doc, const jv_line_t *line, char *out, size_t cap, jv_kind_t *kind);

    /* What the whole widget says when every row has the same state (the title is the text of the state): the icon and the
     * hint under the title. Never NULL. */
    const char *jv_notice_hint(const char *title, jv_icon_t *icon);

#ifdef __cplusplus
}
#endif

#endif
