#ifndef JSON_PATH_H
#define JSON_PATH_H

/* The path reader of the json_value widget: finds ONE value in a JSON document held in memory, and says whether the document is
 * JSON at all. Checked on the host (tests/host/run-json.sh).
 *
 * The document is parsed once with cJSON (cJSON_ParseWithLengthOpts), as day_weather, stock_chart and weather_data do, then each line
 * of the widget walks the tree by its path (an object by key, an array by index): about 100 lines of ours instead of a second JSON
 * parser. What is added to cJSON:
 *  - a document nested deeper than JP_MAX_DEPTH is refused BEFORE the parse (cJSON recurses: one level costs about 64 bytes of stack
 *    with -Og, 112 with -O0, and the update runs on a task of 8 KB; its own limit is 1000 levels);
 *  - what cJSON lets through and RFC 8259 does not is refused (a control character in a string or between tokens, a \u without four
 *    hex digits); a lone surrogate escape (which cJSON refuses, with the whole document) is read as U+FFFD, and \u0000 (where cJSON
 *    ends the string) as a space; this pass writes in the document, in place, without changing its length;
 *  - a string value is given as well-formed UTF-8: the other bytes are dropped;
 *  - nothing but blanks may follow the value (cJSON accepts text after it unless it is told to require a NUL);
 *  - a tree needs memory: the free memory is read before the parse (jp_free_fn) and compared with jp_memory_bound(); too little is
 *    JP_NO_MEMORY, a transient error, never a false "Not JSON". A parse that fails with the memory gone since is also JP_NO_MEMORY.
 * cJSON_InitHooks is never called (it is global and not thread safe).
 *
 * What cJSON decides, and this widget follows: the first of two equal keys is the one read (cJSON_GetObjectItemCaseSensitive); a
 * UTF-8 byte order mark at the start is skipped; a number is a double (an integer over 2^53 is rounded, 1e999 is infinite and shown
 * as "Not a value"); a number is read with strtod, so 01, 1. and -.5 are accepted with the value that was meant.
 *
 * Path syntax: `a.b[0].c`. A key is any run of characters other than '.', '[' and ']'; an index is `[` digits `]`.
 * A leading `$` or `$.` is tolerated (`$.a.b`, `$[0]`), blanks around the whole path are ignored, an empty path (or
 * `$`) is the document itself. No filters, wildcards, slices, recursive descent or quoted keys. */

#include <stdbool.h>
#include <stddef.h>

#define JP_MAX_STEPS    12              /* steps of a path */
#define JP_MAX_DEPTH    32              /* nesting of the document: deeper is refused (JP_TOO_DEEP) */
#define JP_KEY_MAX      63              /* bytes of a key that can be compared (a longer key never matches) */
#define JP_TEXT_MAX     96              /* bytes kept of a string value, with its NUL */
#define JP_NUMBER_MAX   63              /* characters of a text that is shown as a number */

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
    double      number;                 /* JP_NUMBER: a double, as cJSON has it */
    char        text[JP_TEXT_MAX];      /* JP_STRING: UTF-8, NUL-terminated, cut on a character */
    bool        truncated;              /* the string had more than fits in `text` */
} jp_value_t;

typedef enum {
    JP_FOUND = 0,
    JP_NOT_FOUND,                       /* the document is JSON but nothing is at that path */
    JP_NOT_JSON,                        /* empty, cut short, or not JSON: no value is given */
    JP_TOO_DEEP,                        /* nested deeper than JP_MAX_DEPTH */
    JP_NO_MEMORY,                       /* not enough memory for the tree of the document */
} jp_result_t;

typedef struct jp_doc jp_doc_t;         /* a cJSON tree */

/* The free memory, in bytes, that the parse may use (the widget gives the free PSRAM: with CONFIG_SPIRAM_USE_MALLOC a cJSON node goes
 * to the internal RAM first and to the PSRAM when it is full). */
typedef size_t (*jp_free_fn)(void);

#define JP_BYTES_PER_DOC_BYTE   24      /* the worst measured: [1,1,1,...] costs 22 bytes of tree per byte of document */
#define JP_SLACK                16384

#ifdef __cplusplus
extern "C" {
#endif

    /* Reads `s` (NUL-terminated) into `out`. The keys point into `s`. False for a path that is not in the syntax above
     * (an empty key, an unclosed or empty bracket, an index that is not a number, more than JP_MAX_STEPS steps). */
    bool jp_path_parse(const char *s, jp_path_t *out);

    /* What a tree of a document of `len` bytes can take at most. */
    size_t jp_memory_bound(size_t len);

    /* Checks and parses doc[0..len), which is written to (see above, the length does not change). JP_FOUND (and *out set) when it
     * is JSON; JP_NOT_JSON; JP_TOO_DEEP; JP_NO_MEMORY. free_memory may be NULL (no check). On any other result than JP_FOUND, *out
     * is NULL. */
    jp_result_t jp_parse(char *doc, size_t len, jp_free_fn free_memory, jp_doc_t **out);

    /* The value at `path`: JP_FOUND or JP_NOT_FOUND. `out` is only meaningful with JP_FOUND. */
    jp_result_t jp_extract(const jp_doc_t *doc, const jp_path_t *path, jp_value_t *out);

    void jp_free(jp_doc_t *doc);        /* NULL is fine */

    /* True when s[0..len) is a JSON number: -?(0|[1-9][0-9]*)(.[0-9]+)?([eE][+-]?[0-9]+)? */
    bool jp_is_number(const char *s, size_t len);

    /* Shortens s[0..*len) to the last complete UTF-8 character (a cut sequence at the end is dropped); *len is updated. */
    void jp_utf8_trim_end(const char *s, size_t *len);

#ifdef __cplusplus
}
#endif

#endif
