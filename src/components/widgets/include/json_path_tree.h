#ifndef JSON_PATH_TREE_H
#define JSON_PATH_TREE_H

/* The path reader of the json_value widget on a cJSON tree (the way day_weather, stock_chart and weather_data read their
 * documents): the document is parsed once with cJSON_ParseWithLengthOpts, then each line of the widget walks the tree by
 * its path (an object by key, an array by index). The path syntax is the one of json_path.h (jp_path_parse).
 *
 * What is added to cJSON:
 *  - a document nested deeper than JP_MAX_DEPTH is refused BEFORE the parse (cJSON recurses: one level costs about 64 bytes of
 *    stack with -Og, 112 with -O0, and the update runs on a task of 8 KB; its own limit is 1000 levels);
 *  - what cJSON lets through and RFC 8259 does not is refused (a control character in a string or between tokens, a \\u without
 *    four hex digits); a lone surrogate escape (which cJSON refuses, with the whole document) is read as U+FFFD, and \\u0000
 *    (where cJSON ends the string) as a space;
 *  - a string value is given as well-formed UTF-8: the other bytes are dropped;
 *  - nothing but blanks may follow the value (cJSON accepts text after it unless it is told to require a NUL);
 *  - a tree needs memory: the free memory is read before the parse (jt_free_fn) and compared with jt_memory_bound(); too little
 *    is JP_NO_MEMORY, a transient error, never a false "Not JSON". A parse that fails with the memory gone since is also
 *    JP_NO_MEMORY.
 * cJSON_InitHooks is never called (it is global and not thread safe). A UTF-8 byte order mark at the start is skipped by cJSON.
 * The first of two equal keys is the one read (cJSON_GetObjectItemCaseSensitive). */

#include "json_path.h"

typedef struct {
    jp_type_t   type;
    bool        boolean;                /* JP_BOOL */
    double      number;                 /* JP_NUMBER: a double, as cJSON has it (an integer over 2^53 is rounded; 1e999 is inf) */
    char        text[JP_TEXT_MAX];      /* JP_STRING: UTF-8, NUL-terminated, cut on a character */
    bool        truncated;              /* the string had more than fits in `text` */
} jt_value_t;

typedef struct jt_doc jt_doc_t;         /* a cJSON tree */

/* The free memory, in bytes, that the parse may use (the widget gives the free PSRAM). */
typedef size_t (*jt_free_fn)(void);

#define JT_BYTES_PER_DOC_BYTE   24      /* the worst measured: [1,1,1,...] costs 22 bytes of tree per byte of document */
#define JT_SLACK                16384

#ifdef __cplusplus
extern "C" {
#endif

    /* What a tree of a document of `len` bytes can take at most. */
    size_t jt_memory_bound(size_t len);

    /* Checks and parses doc[0..len). The document is written to, in place and without changing its length: a lone surrogate
     * escape becomes \\uFFFD and \\u0000 becomes \\u0020 (see the .c). JP_FOUND (and *out set) when it is JSON; JP_NOT_JSON; JP_TOO_DEEP; JP_NO_MEMORY.
     * free_memory may be NULL (no check). On any other result than JP_FOUND, *out is NULL. */
    jp_result_t jt_parse(char *doc, size_t len, jt_free_fn free_memory, jt_doc_t **out);

    /* The value at `path`: JP_FOUND, or JP_NOT_FOUND. `out` is only meaningful with JP_FOUND. */
    jp_result_t jt_extract(const jt_doc_t *doc, const jp_path_t *path, jt_value_t *out);

    void jt_free(jt_doc_t *doc);        /* NULL is fine */

#ifdef __cplusplus
}
#endif

#endif
