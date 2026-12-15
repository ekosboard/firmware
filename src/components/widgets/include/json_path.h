#ifndef JSON_PATH_H
#define JSON_PATH_H

/* The path reader of the json_value widget: finds ONE value in a JSON document held in memory, and says whether the
 * document is JSON at all. Pure C, no ESP-IDF call, no allocation, checked on the host (tests/host/run-json.sh).
 *
 * Why not cJSON: cJSON builds a tree of the whole document with one small allocation per value, in the internal RAM.
 * A document of 64 KB (the ceiling of the widget) can need several hundred KB that way, and the answer to a failed
 * allocation would be a false "Not JSON". Here the document is read once, left to right, with a stack of
 * JP_MAX_DEPTH small frames (about 260 bytes) and nothing else: the memory used does not depend on the document.
 *
 * Path syntax: `a.b[0].c`. A key is any run of characters other than '.', '[' and ']'; an index is `[` digits `]`.
 * A leading `$` or `$.` is tolerated (`$.a.b`, `$[0]`), blanks around the whole path are ignored, an empty path (or
 * `$`) is the document itself. No filters, wildcards, slices, recursive descent or quoted keys.
 *
 * The document is checked as a whole (RFC 8259: strict numbers, strings with their escapes, no trailing comma, nothing
 * after the value; a UTF-8 byte order mark at the start is skipped; any value may be the top-level one). The first
 * match wins when a key is repeated. */

#include <stdbool.h>
#include <stddef.h>

#define JP_MAX_STEPS    12              /* steps of a path */
#define JP_MAX_DEPTH    32              /* nesting of the document: deeper is refused (JP_TOO_DEEP) */
#define JP_KEY_MAX      63              /* bytes of a key that can be compared (a longer key never matches) */
#define JP_TEXT_MAX     96              /* bytes kept of a string value, with its NUL */
#define JP_NUMBER_MAX   63              /* characters of a number kept as text */

typedef struct {
    const char     *key;                /* inside the path string given to jp_path_parse(): it must outlive the path */
    size_t          key_len;
    unsigned long   index;
    bool            is_index;
} jp_step_t;

typedef struct {
    jp_step_t       step[JP_MAX_STEPS];
    size_t          count;
} jp_path_t;

typedef enum { JP_NULL = 0, JP_BOOL, JP_NUMBER, JP_STRING, JP_OBJECT, JP_ARRAY } jp_type_t;

typedef struct {
    jp_type_t   type;
    bool        boolean;                /* JP_BOOL */
    char        number[JP_NUMBER_MAX + 1];  /* JP_NUMBER: the characters of the number as the document has them */
    bool        number_too_long;        /* more than JP_NUMBER_MAX characters: `number` is empty */
    char        text[JP_TEXT_MAX];      /* JP_STRING: decoded (escapes, \u), UTF-8, NUL-terminated, cut on a character */
    bool        truncated;              /* the string had more than fits in `text` */
} jp_value_t;

typedef enum {
    JP_FOUND = 0,
    JP_NOT_FOUND,                       /* the document is JSON but nothing is at that path */
    JP_NOT_JSON,                        /* empty, cut short, or not JSON: no value is given */
    JP_TOO_DEEP,                        /* nested deeper than JP_MAX_DEPTH */
    JP_NO_MEMORY,                       /* not enough memory for the tree of the document (json_path_tree.h) */
} jp_result_t;

#ifdef __cplusplus
extern "C" {
#endif

    /* Reads `s` (NUL-terminated) into `out`. The keys point into `s`. False for a path that is not in the syntax above
     * (an empty key, an unclosed or empty bracket, an index that is not a number, more than JP_MAX_STEPS steps). */
    bool jp_path_parse(const char *s, jp_path_t *out);

    /* The value at `path` in doc[0..len). `out` is the working area of the read (no copy on the stack): what it holds is
     * only meaningful when JP_FOUND is returned. A document that is not valid JSON gives JP_NOT_JSON even when the path is
     * found before the error. */
    jp_result_t jp_extract(const char *doc, size_t len, const jp_path_t *path, jp_value_t *out);

    /* True when s[0..len) is a JSON number: -?(0|[1-9][0-9]*)(.[0-9]+)?([eE][+-]?[0-9]+)? */
    bool jp_is_number(const char *s, size_t len);

    /* Shortens s[0..*len) to the last complete UTF-8 character (a cut sequence at the end is dropped); *len is updated. */
    void jp_utf8_trim_end(const char *s, size_t *len);

#ifdef __cplusplus
}
#endif

#endif
