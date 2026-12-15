/* Host test of json_path_tree.c: the path reader of json_value on a cJSON tree. What it checks: the walk (keys, indexes, `$.`),
 * the types, the details that cJSON decides (equal keys, nesting, text after the value, byte order mark, numbers out of the
 * range of a double, strings), the memory (the peak of a parse of a document of 64 KB, counted with cJSON hooks set here, in
 * the test only; the firmware never calls cJSON_InitHooks) and the answer to a parse without memory.
 * Run: sh run-json.sh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "cJSON.h"
#include "json_path_tree.h"

static int g_checks, g_fail;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* a document is parsed from a copy: the parse may write in it, and ASan sees a read past its end */
static jp_result_t get(const char *doc, const char *path, jt_value_t *v)
{
    jp_path_t p;
    if (!jp_path_parse(path, &p))
        return JP_NOT_FOUND;
    const size_t n = strlen(doc);
    char *c = malloc(n ? n : 1);
    memcpy(c, doc, n);
    jt_doc_t *t;
    jp_result_t r = jt_parse(c, n, NULL, &t);
    if (r == JP_FOUND)
    {
        r = jt_extract(t, &p, v);
        jt_free(t);
    }
    free(c);
    return r;
}

static bool is_text(const char *doc, const char *path, const char *want)
{
    jt_value_t v;
    return get(doc, path, &v) == JP_FOUND && v.type == JP_STRING && strcmp(v.text, want) == 0;
}
static bool is_num(const char *doc, const char *path, double want)
{
    jt_value_t v;
    return get(doc, path, &v) == JP_FOUND && v.type == JP_NUMBER && v.number == want;
}

static void test_walk(void)
{
    jt_value_t v;
    CHECK(is_num("{\"a\":{\"b\":[10,20,{\"c\":3.5}]}}", "a.b[2].c", 3.5));
    CHECK(is_num("{\"a\":{\"b\":[10,20,{\"c\":3.5}]}}", "$.a.b[1]", 20));
    CHECK(is_num("[1,[2,3],4]", "[1][1]", 3));
    CHECK(is_num("[1,[2,3],4]", "$[2]", 4));
    CHECK(get("{\"a\":1}", "b", &v) == JP_NOT_FOUND);
    CHECK(get("{\"a\":1}", "a.b", &v) == JP_NOT_FOUND);          /* a key into a number */
    CHECK(get("[1,2]", "[2]", &v) == JP_NOT_FOUND);
    CHECK(get("[1,2]", "a", &v) == JP_NOT_FOUND);                /* a key into an array */
    CHECK(get("{\"0\":1}", "[0]", &v) == JP_NOT_FOUND);          /* an index into an object */
    CHECK(get("[1,2]", "[99999999999]", &v) == JP_NOT_FOUND && get("[1,2]", "[4294967296]", &v) == JP_NOT_FOUND);
    CHECK(get("{\"a\":1}", "", &v) == JP_FOUND && v.type == JP_OBJECT);
    CHECK(get("[1]", "$", &v) == JP_FOUND && v.type == JP_ARRAY);
    CHECK(get("{\"a\":[]}", "a", &v) == JP_FOUND && v.type == JP_ARRAY);
    CHECK(get("{\"a\":{}}", "a", &v) == JP_FOUND && v.type == JP_OBJECT);
    CHECK(get("42", "", &v) == JP_FOUND && v.type == JP_NUMBER && v.number == 42);
    CHECK(get("\"x\"", "", &v) == JP_FOUND && v.type == JP_STRING);
    /* case matters; the key may be any text, also with a space or an escape */
    CHECK(get("{\"A\":1}", "a", &v) == JP_NOT_FOUND);
    CHECK(is_num("{\"a b\":9}", "a b", 9));
    CHECK(is_num("{\"a\\u0062\":7}", "ab", 7));
    CHECK(is_num("{\"\\u00e9\":8}", "\xc3\xa9", 8));
    /* a key longer than JP_KEY_MAX never matches */
    char longkey[120], doc[200];
    memset(longkey, 'k', 100);
    longkey[100] = '\0';
    snprintf(doc, sizeof doc, "{\"%s\":1}", longkey);
    CHECK(get(doc, longkey, &v) == JP_NOT_FOUND);
}

static void test_types(void)
{
    jt_value_t v;
    CHECK(get("{\"a\":null}", "a", &v) == JP_FOUND && v.type == JP_NULL);
    CHECK(get("{\"a\":true}", "a", &v) == JP_FOUND && v.type == JP_BOOL && v.boolean);
    CHECK(get("{\"a\":false}", "a", &v) == JP_FOUND && v.type == JP_BOOL && !v.boolean);
    CHECK(get("{\"a\":\"true\"}", "a", &v) == JP_FOUND && v.type == JP_STRING);
    CHECK(is_text("{\"a\":\"\"}", "a", ""));
    CHECK(is_text("{\"a\":\"  x  \"}", "a", "  x  "));
    CHECK(is_num("{\"a\":-0.5e1}", "a", -5.0));
    CHECK(is_num("{\"a\":1E3}", "a", 1000.0));
    CHECK(is_text("{\"a\":\"x\\ny\\t\\\"\\\\\\/\"}", "a", "x\ny\t\"\\/"));
    CHECK(is_text("{\"a\":\"\\u00e9\\u20ac\\ud83d\\ude00\"}", "a", "\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80"));
}

/* the points that were to be decided */
static void test_details(void)
{
    jt_value_t v;
    /* two equal keys: the first one (cJSON_GetObjectItemCaseSensitive); a path that is only in the second is not found */
    CHECK(is_num("{\"a\":1,\"a\":2}", "a", 1));
    CHECK(get("null", "", &v) == JP_FOUND && v.type == JP_NULL);
    CHECK(get("{\"a\":{\"b\":1},\"a\":{\"c\":2}}", "a.c", &v) == JP_NOT_FOUND);
    /* the nesting: 32 levels are read, 33 are refused before the parse */
    char deep[200];
    size_t n = 0;
    for (int i = 0; i < JP_MAX_DEPTH; i++) deep[n++] = '[';
    deep[n++] = '7';
    for (int i = 0; i < JP_MAX_DEPTH; i++) deep[n++] = ']';
    deep[n] = '\0';
    CHECK(get(deep, "[0]", &v) == JP_FOUND && v.type == JP_ARRAY);
    memmove(deep + 1, deep, n + 1);
    deep[0] = '[';
    deep[n + 1] = ']';
    deep[n + 2] = '\0';
    CHECK(get(deep, "", &v) == JP_TOO_DEEP);
    CHECK(get("{\"a\":\"[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[\"}", "a", &v) == JP_FOUND);   /* brackets in a text do not count */
    char *thousand = malloc(2100);
    memset(thousand, '[', 1000);
    memset(thousand + 1000, ']', 1000);
    thousand[2000] = '\0';
    CHECK(get(thousand, "", &v) == JP_TOO_DEEP);                 /* the limit of cJSON itself would have been 1000 */
    free(thousand);
    /* what follows the value: blanks only; the text after it is refused, a second document too */
    CHECK(get("{\"a\":1} \n\t\r", "a", &v) == JP_FOUND);
    CHECK(get("{\"a\":1} x", "a", &v) == JP_NOT_JSON);
    CHECK(get("{\"a\":1}{\"a\":2}", "a", &v) == JP_NOT_JSON);
    CHECK(get("{\"a\":1},", "a", &v) == JP_NOT_JSON);
    {   /* a NUL after the value is text after it */
        char d[] = { '{', '"', 'a', '"', ':', '1', '}', '\0' };
        jt_doc_t *t;
        jp_result_t r = jt_parse(d, sizeof d, NULL, &t);
        CHECK(r == JP_NOT_JSON && t == NULL);
    }
    /* a byte order mark at the start is skipped, two of them are not JSON */
    CHECK(is_num("\xEF\xBB\xBF{\"a\":5}", "a", 5));
    CHECK(get("\xEF\xBB\xBF\xEF\xBB\xBF{\"a\":5}", "a", &v) == JP_NOT_JSON);
    CHECK(get("\xEF\xBB\xBF", "", &v) == JP_NOT_JSON);
    CHECK(get("", "", &v) == JP_NOT_JSON && get(" \n", "", &v) == JP_NOT_JSON);
    CHECK(get("{\"a\":1", "a", &v) == JP_NOT_JSON && get("{\"a\":", "a", &v) == JP_NOT_JSON && get("{\"a", "a", &v) == JP_NOT_JSON);
    CHECK(get("{\"a\":1,}", "a", &v) == JP_NOT_JSON && get("[1,]", "[0]", &v) == JP_NOT_JSON);
    CHECK(get("<html>", "", &v) == JP_NOT_JSON && get("{a:1}", "a", &v) == JP_NOT_JSON && get("{'a':1}", "a", &v) == JP_NOT_JSON);
    /* control characters: raw ones in a string or between tokens are not JSON; \u0000 is a space, a lone surrogate U+FFFD */
    CHECK(get("{\"a\":\"x\ny\"}", "a", &v) == JP_NOT_JSON && get("{\"a\":\"x\ty\"}", "a", &v) == JP_NOT_JSON);
    CHECK(get("\v{\"a\":1}", "a", &v) == JP_NOT_JSON && get("{\"a\":1\f}", "a", &v) == JP_NOT_JSON);
    CHECK(is_text("{\"a\":\"x\\u0000y\"}", "a", "x y"));
    CHECK(is_text("{\"a\":\"\\ud83d\"}", "a", "\xef\xbf\xbd") && is_text("{\"a\":\"\\ude00\"}", "a", "\xef\xbf\xbd"));
    CHECK(is_text("{\"a\":\"\\ud83dx\"}", "a", "\xef\xbf\xbdx"));
    CHECK(is_text("{\"a\":\"\\ud83d\\u0041\"}", "a", "\xef\xbf\xbd" "A"));
    CHECK(is_text("{\"a\":\"\\ud83d\\ude00\\ud83d\\ude01\"}", "a", "\xf0\x9f\x98\x80\xf0\x9f\x98\x81"));
    CHECK(get("{\"a\":\"\\u12g4\"}", "a", &v) == JP_NOT_JSON && get("{\"a\":\"\\u12\"}", "a", &v) == JP_NOT_JSON);
    CHECK(get("{\"a\":\"\\q\"}", "a", &v) == JP_NOT_JSON && get("{\"a\":\"abc\\", "a", &v) == JP_NOT_JSON);
    /* bytes that are not UTF-8 in a text are dropped, an incomplete sequence at the end too */
    CHECK(is_text("{\"a\":\"a\xff" "b\"}", "a", "ab") && is_text("{\"a\":\"a\xc3\"}", "a", "a"));
    CHECK(is_text("{\"a\":\"\xc0\x80z\"}", "a", "z") && is_text("{\"a\":\"\xed\xa0\x80z\"}", "a", "z"));
    /* numbers: a double, as cJSON has it. 2^53 + 1 is rounded; 1e999 is inf (the widget shows "Not a value"); more than 63
     * characters are a number (the old reader refused them) */
    CHECK(is_num("{\"a\":9007199254740991}", "a", 9007199254740991.0));
    CHECK(is_num("{\"a\":9007199254740993}", "a", 9007199254740992.0));
    CHECK(is_num("{\"a\":18446744073709551616}", "a", 18446744073709551616.0));
    CHECK(get("{\"a\":1e999}", "a", &v) == JP_FOUND && v.type == JP_NUMBER && isinf(v.number));
    CHECK(is_num("{\"a\":1e-999}", "a", 0.0));
    CHECK(is_num("{\"a\":-0}", "a", 0.0));
    CHECK(get("{\"a\":1234567890123456789012345678901234567890123456789012345678901234567890}", "a", &v) == JP_FOUND && v.type == JP_NUMBER);
    CHECK(is_num("{\"a\":01}", "a", 1) && is_num("{\"a\":1.}", "a", 1));   /* cJSON reads them with strtod */
    CHECK(get("{\"a\":+1}", "a", &v) == JP_NOT_JSON && get("{\"a\":NaN}", "a", &v) == JP_NOT_JSON && get("{\"a\":Infinity}", "a", &v) == JP_NOT_JSON);
    /* a text longer than the room is cut after a whole character and says so */
    char longtext[240], d2[300];
    memset(longtext, 'x', 200);
    longtext[200] = '\0';
    snprintf(d2, sizeof d2, "{\"a\":\"%s\"}", longtext);
    CHECK(get(d2, "a", &v) == JP_FOUND && v.truncated && strlen(v.text) == JP_TEXT_MAX - 1);
    for (int pad = 0; pad < 4; pad++)    /* a 3-byte character across the cut: all of it or none of it */
    {
        char t[200];
        memset(t, 'y', 93 + pad);
        memcpy(t + 93 + pad, "\xe2\x82\xac", 3);
        t[96 + pad] = '\0';
        snprintf(d2, sizeof d2, "{\"a\":\"%s\"}", t);
        CHECK(get(d2, "a", &v) == JP_FOUND && 1);
        size_t m = strlen(v.text);
        jp_utf8_trim_end(v.text, &m);
        CHECK(m == strlen(v.text));      /* it ends on a character */
    }
}

/* ------------------------------------------------------------------------------------------------ memory */

/* the model of the board: a cJSON node is 36 bytes on a 32-bit target (64 here), every block costs 8 bytes more (heap header and
 * alignment). Hooks are set here only; the firmware never calls cJSON_InitHooks (global, not thread safe). */
static size_t m_cur, m_peak, m_blocks, m_fail_after = (size_t)-1, m_count;
static size_t cost(size_t n) { if (n == sizeof(cJSON)) n = 36; return ((n + 3) & ~(size_t)3) + 8; }
static void *hook_malloc(size_t n)
{
    if (m_count++ >= m_fail_after)
        return NULL;
    size_t *p = malloc(n + sizeof(size_t) * 2);
    if (p == NULL) return NULL;
    *p = n;
    m_cur += cost(n);
    if (m_cur > m_peak) m_peak = m_cur;
    m_blocks++;
    return p + 2;
}
static void hook_free(void *q)
{
    if (q == NULL) return;
    size_t *p = (size_t *)q - 2;
    m_cur -= cost(*p);
    free(p);
}

static char *make_doc(int kind, size_t target, size_t *len)
{
    char *b = malloc(target + 128);
    size_t n = 0;
    if (kind == 0)          /* a list of objects with small values: the real thing */
    {
        n += (size_t)sprintf(b + n, "[");
        for (int i = 0; n + 90 < target; i++)
            n += (size_t)sprintf(b + n, "%s{\"id\":%d,\"name\":\"item%d\",\"v\":%d.%02d,\"ok\":%s,\"t\":null}", i ? "," : "", i, i, i % 100, i % 97, i % 2 ? "true" : "false");
        n += (size_t)sprintf(b + n, "]");
    }
    else if (kind == 1)     /* the worst: one node for two bytes */
    {
        b[n++] = '[';
        for (int i = 0; n + 3 < target; i++) { b[n++] = (char)('0' + i % 10); b[n++] = ','; }
        b[n - 1] = ']';
    }
    else if (kind == 2)     /* empty objects and arrays */
    {
        b[n++] = '[';
        for (int i = 0; n + 4 < target; i++) { b[n++] = i % 2 ? '[' : '{'; b[n++] = i % 2 ? ']' : '}'; b[n++] = ','; }
        b[n - 1] = ']';
    }
    else                    /* one object with many short keys */
    {
        b[n++] = '{';
        for (int i = 0; n + 24 < target; i++)
            n += (size_t)sprintf(b + n, "%s\"k%d\":%d", i ? "," : "", i, i);
        b[n++] = '}';
    }
    b[n] = '\0';
    *len = n;
    return b;
}

static size_t fake_free;
static size_t free_fn(void) { return fake_free; }
static int g_calls;
static size_t free_then_low(void) { return g_calls++ == 0 ? (size_t)64 << 20 : 100; }

static void test_memory(void)
{
    static const char *const names[] = { "list of objects", "array of digits", "empty objects", "object of short keys" };
    printf("peak memory of a parse (32-bit model, +8 per block), documents of about 64 KB:\n");
    cJSON_Hooks h = { hook_malloc, hook_free };
    for (int kind = 0; kind < 4; kind++)
    {
        size_t len;
        char *d = make_doc(kind, 65536, &len);
        m_cur = m_peak = m_blocks = m_count = 0;
        m_fail_after = (size_t)-1;
        cJSON_InitHooks(&h);
        jt_doc_t *t;
        const jp_result_t r = jt_parse(d, len, NULL, &t);
        cJSON_InitHooks(NULL);
        printf("  %-22s %6zu bytes -> %8zu bytes (%5.1f x) in %6zu blocks, peak %s\n", names[kind], len, m_peak, (double)m_peak / (double)len, m_blocks,
               r == JP_FOUND ? "ok" : "NOT PARSED");
        CHECK(r == JP_FOUND);
        CHECK(m_peak <= jt_memory_bound(len));                   /* the bound is above the worst of them */
        cJSON_InitHooks(&h);
        jt_free(t);
        cJSON_InitHooks(NULL);
        CHECK(m_cur == 0);                                       /* all given back */
        free(d);
    }
    /* the free memory is read before the parse: too little is JP_NO_MEMORY, never JP_NOT_JSON */
    size_t len;
    char *d = make_doc(0, 4000, &len);
    jt_doc_t *t;
    fake_free = jt_memory_bound(len) - 1;
    CHECK(jt_parse(d, len, free_fn, &t) == JP_NO_MEMORY && t == NULL);
    fake_free = jt_memory_bound(len);
    CHECK(jt_parse(d, len, free_fn, &t) == JP_FOUND && t != NULL);
    jt_free(t);
    /* a document that is not JSON is "Not JSON" when there is memory; without, nobody can tell, and the answer is "No memory"
     * (a transient error: the next cycle asks again). A document that the first pass refuses is refused whatever the memory. */
    fake_free = 1u << 30;
    CHECK(jt_parse((char[]){ '<', 'h', 't', 'm', 'l', '>' }, 6, free_fn, &t) == JP_NOT_JSON);
    fake_free = 0;
    CHECK(jt_parse((char[]){ '<', 'h', 't', 'm', 'l', '>' }, 6, free_fn, &t) == JP_NO_MEMORY);
    CHECK(jt_parse((char[]){ '{', '"', 'a', '"', ':', '\v', '1', '}' }, 8, free_fn, &t) == JP_NOT_JSON);
    /* an allocation that fails inside the parse (the memory went away since the check): with the check passed and the memory
     * gone after, it is JP_NO_MEMORY; with no check at all it can only be JP_NOT_JSON. Never a crash, never a leak. */
    for (size_t after = 0; after < 120; after++)
    {
        m_cur = m_peak = m_blocks = m_count = 0;
        m_fail_after = after;
        cJSON_InitHooks(&h);
        g_calls = 0;
        const jp_result_t r = jt_parse(d, len, free_then_low, &t);
        const jp_result_t r2 = jt_parse(d, len, NULL, &t);
        if (r2 == JP_FOUND)
            jt_free(t);
        if (r == JP_FOUND)
            jt_free(t);
        cJSON_InitHooks(NULL);
        CHECK(r == JP_NO_MEMORY || r == JP_FOUND);
        CHECK(r2 == JP_NOT_JSON || r2 == JP_FOUND);
        CHECK(m_cur == 0);
    }
    m_fail_after = (size_t)-1;
    free(d);
}

int main(void)
{
    test_walk();
    test_types();
    test_details();
    test_memory();
    CHECK(jt_memory_bound(0) == JT_SLACK && jt_memory_bound(65536) == 65536 * JT_BYTES_PER_DOC_BYTE + JT_SLACK);
    CHECK(jt_parse(NULL, 5, NULL, &(jt_doc_t *){ NULL }) == JP_NOT_JSON);
    jt_free(NULL);
    printf("json_path_tree: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
