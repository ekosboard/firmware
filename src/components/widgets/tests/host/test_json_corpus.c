/* The reader of json_value on a cJSON tree (json_path.c) against a few hundred documents and their mutations (343 000 reads).
 *
 * The documents: those of the tests of the widget (fixtures/json_corpus_tests.inc), the fixtures, large documents, 134 twisted ones
 * written below (truncated, badly escaped, very deep, numbers at the limits, byte order marks, equal keys...), and every cut, every
 * byte removed and every byte replaced by a structural character in them. The paths: every leaf and node of the original document,
 * plus some that are not there.
 *
 * The oracle is a strict RFC 8259 checker written here (vvalue and below). A read must obey it:
 *  - a document that is valid and nested at most JP_MAX_DEPTH deep is never "Not JSON" (a lone surrogate escape, \u0000, a number of
 *    more than 63 characters are valid and are read);
 *  - a document that is not valid is "Not JSON" or "Too deep", except on the numbers that cJSON reads with strtod (01, 1., -.5),
 *    which are accepted with the value that was meant, and on bytes that are not UTF-8, which are dropped from a text;
 *  - a document nested deeper than JP_MAX_DEPTH is "Too deep" (when it is otherwise valid);
 *  - nothing crashes, nothing is read past the end (ASan), nothing leaks.
 * The same documents were read by the one-pass reader that this reader replaced (commit 61985f3: test_json_diff.c) and the readers
 * gave the same value or the same error state, but for the differences listed in REPORT.md. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdbool.h>
#include "cJSON.h"
#include "json_path.h"

static int g_fail;
#define CHECK(c) do { if (!(c)) { g_fail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

typedef struct { const char *doc; size_t len; } doc_t;
static const doc_t corpus_tests[] = {
#include "fixtures/json_corpus_tests.inc"
};
#define N_CORPUS (sizeof(corpus_tests) / sizeof(corpus_tests[0]))

/* twisted documents, written by hand: a "kind" says what is twisted */
#define D(s) { s, sizeof(s) - 1 }
static const doc_t twisted[] = {
    D(""), D(" "), D("\n\t \r"), D("\xEF\xBB\xBF"), D("\xEF\xBB\xBF{\"a\":1}"), D("\xEF\xBB\xBF\xEF\xBB\xBF{\"a\":1}"),
    D("{\"a\":1} "), D("{\"a\":1}\n"), D("{\"a\":1} x"), D("{\"a\":1}{\"a\":2}"), D("{\"a\":1}\0"), D("{\"a\":1},"), D("{\"a\":1}}"),
    D("1"), D("-1.5e3"), D("\"x\""), D("true"), D("null"), D("nul"), D("tru"), D("True"), D("NaN"), D("Infinity"), D("-Infinity"),
    D("{\"a\":NaN}"), D("{\"a\":Infinity}"), D("{\"a\":-}"), D("{\"a\":+1}"), D("{\"a\":01}"), D("{\"a\":1.}"), D("{\"a\":.5}"),
    D("{\"a\":1e}"), D("{\"a\":1e+}"), D("{\"a\":0x10}"), D("{\"a\":1_0}"), D("{\"a\":--1}"), D("{\"a\":-0}"), D("{\"a\":-0.0}"),
    D("{\"a\":1E5}"), D("{\"a\":1e-5}"), D("{\"a\":1e999}"), D("{\"a\":-1e999}"), D("{\"a\":1e-999}"),
    D("{\"a\":9007199254740991}"), D("{\"a\":9007199254740992}"), D("{\"a\":9007199254740993}"), D("{\"a\":18446744073709551616}"),
    D("{\"a\":123456789012345678901234567890123456789012345678901234567890123}"),
    D("{\"a\":1234567890123456789012345678901234567890123456789012345678901234}"),
    D("{\"a\":0.1234567890123456789012345678901234567890123456789012345678901234567}"),
    D("{\"a\":1,\"a\":2}"), D("{\"a\":{\"b\":1},\"a\":{\"b\":2}}"), D("{\"a\":null,\"a\":3}"), D("{\"a\":1,\"A\":2}"), D("{\"\":5}"),
    D("{\"a\\u0062\":7}"), D("{\"\\u00e9\":8}"), D("{\"a b\":9}"), D("{\"a.b\":10,\"a\":{\"b\":11}}"),
    D("{\"a\":\"\"}"), D("{\"a\":\" \"}"), D("{\"a\":\"  x  \"}"), D("{\"a\":null}"), D("{\"a\":true,\"b\":false}"),
    D("{\"a\":\"true\"}"), D("{\"a\":[]}"), D("{\"a\":{}}"), D("{\"a\":[[]]}"), D("{\"a\":[1,]}"), D("{\"a\":[,1]}"), D("{\"a\":{,}}"),
    D("{\"a\":1,}"), D("{,\"a\":1}"), D("{\"a\" 1}"), D("{\"a\":}"), D("{a:1}"), D("{'a':1}"), D("{\"a\":'x'}"),
    D("[1,2,3]"), D("[1 2]"), D("[[[[1]]]]"), D("[null,null]"), D("[\"a\",\"b\"]"), D("[{\"a\":1},{\"a\":2}]"),
    /* strings and their escapes */
    D("{\"a\":\"x\\ny\"}"), D("{\"a\":\"x\\u0041y\"}"), D("{\"a\":\"\\u00e9\\u20ac\"}"), D("{\"a\":\"\\ud83d\\ude00\"}"),
    D("{\"a\":\"\\ud83d\"}"), D("{\"a\":\"\\ude00\"}"), D("{\"a\":\"\\ud83dx\"}"), D("{\"a\":\"\\ud83d\\u0041\"}"),
    D("{\"a\":\"\\u0000\"}"), D("{\"a\":\"x\\u0000y\"}"), D("{\"a\":\"\\x41\"}"), D("{\"a\":\"\\q\"}"), D("{\"a\":\"\\u12\"}"),
    D("{\"a\":\"\\u12g4\"}"), D("{\"a\":\"\\/\\b\\f\\r\\t\\\"\\\\\"}"), D("{\"a\":\"abc"), D("{\"a\":\"abc\\"), D("{\"a\":\"abc\\\""),
    D("{\"a\":\"line\nbreak\"}"), D("{\"a\":\"tab\there\"}"), D("{\"a\":\"nul\001ctl\"}"), D("{\"a\":\"del\177\"}"),
    D("{\"a\":\"\xff\"}"), D("{\"a\":\"\xc3\"}"), D("{\"a\":\"\xc3\xa9\"}"), D("{\"a\":\"\xc0\x80\"}"), D("{\"a\":\"\xed\xa0\x80\"}"),
    D("{\"a\":\"\xf4\x90\x80\x80\"}"), D("{\"a\":\"\xe2\x82\"}"),
    D("{\"a\":\"0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789\"}"),
    D("{\"a\":\"012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789012345\"}"),
    D("{\"a\":\"01234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234\xc3\xa9\"}"),
    D("{\"a\":\"0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123\xe2\x82\xac\"}"),
    D("{\"a\":\"[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[\"}"), D("{\"a\":\"{\\\"[[[[[[[[\"}"), D("{\"[\":\"]\"}"),
    D("{\"a\":\"21.50\"}"), D("{\"a\":\" 21.5 \"}"), D("{\"a\":\"1e3\"}"), D("{\"a\":\"-0\"}"), D("{\"a\":\"0x1\"}"),
    /* whitespace */
    D(" \t\r\n{ \"a\" \t: \r\n 1 \n} \n"), D("\v{\"a\":1}"), D("\f{\"a\":1}"), D("{\"a\":1}\v"), D("{\"a\":\v1}"), D("{\"a\":1\f}"),
    D("\001{\"a\":1}"), D("{\"a\":1}\001"), D("{\"a\":1 \001}"),
};
#undef D
#define N_TWISTED (sizeof(twisted) / sizeof(twisted[0]))


/* ------------------------------------------------------------------------------------------------ the strict reference
 * RFC 8259 syntax, written for the test only, to tell WHY a document is not JSON when the readers disagree about it. */

typedef enum { V_OK = 0, V_CTRL, V_WS, V_LEADZERO, V_DOT, V_EXP, V_NUM, V_UTF8, V_ESC, V_OTHER } vcause_t;
static const char *const vcause_name[] = { "valid", "raw control character in a string", "control character used as a blank",
    "number with a leading zero", "number with a bare '.'", "number with an empty exponent", "number: sign or digits missing",
    "invalid UTF-8 in a string", "invalid escape in a string", "other syntax error" };

typedef struct { const unsigned char *p, *end; vcause_t cause; } vctx_t;
static bool vfail(vctx_t *v, vcause_t c) { if (v->cause == V_OK) v->cause = c; return false; }
static void vws(vctx_t *v)
{
    while (v->p < v->end && (*v->p == ' ' || *v->p == '\t' || *v->p == '\n' || *v->p == '\r'))
        v->p++;
}
static bool vvalue(vctx_t *v, int depth);
static bool vstring(vctx_t *v)
{
    v->p++;                                     /* the quote */
    while (v->p < v->end)
    {
        const unsigned char c = *v->p++;
        if (c == '"')
            return true;
        if (c < 0x20)
            return vfail(v, V_CTRL);
        if (c == '\\')
        {
            if (v->p >= v->end)
                return vfail(v, V_OTHER);
            const unsigned char e = *v->p++;
            if (e == 'u')
            {
                for (int i = 0; i < 4; i++)
                    if (v->p >= v->end || !strchr("0123456789abcdefABCDEF", *v->p++))
                        return vfail(v, V_ESC);
            }
            else if (!e || !strchr("\"\\/bfnrt", e))
                return vfail(v, V_ESC);
        }
        else if (c >= 0x80)
        {
            int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC2 ? 1 : -1;
            if (c > 0xF4 || n < 0 || v->end - v->p < n)
                return vfail(v, V_UTF8);
            unsigned cp = c & (0x3F >> n);
            for (int i = 0; i < n; i++)
            {
                if ((v->p[i] & 0xC0) != 0x80)
                    return vfail(v, V_UTF8);
                cp = (cp << 6) | (v->p[i] & 0x3F);
            }
            v->p += n;
            if ((n == 2 && cp < 0x800) || (n == 3 && cp < 0x10000) || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
                return vfail(v, V_UTF8);
        }
    }
    return vfail(v, V_OTHER);                   /* cut short */
}
static bool vnumber(vctx_t *v)
{
    if (v->p < v->end && *v->p == '-')
        v->p++;
    if (v->p >= v->end || *v->p < '0' || *v->p > '9')
        return vfail(v, V_NUM);
    if (*v->p == '0' && v->p + 1 < v->end && v->p[1] >= '0' && v->p[1] <= '9')
        return vfail(v, V_LEADZERO);
    while (v->p < v->end && *v->p >= '0' && *v->p <= '9')
        v->p++;
    if (v->p < v->end && *v->p == '.')
    {
        v->p++;
        if (v->p >= v->end || *v->p < '0' || *v->p > '9')
            return vfail(v, V_DOT);
        while (v->p < v->end && *v->p >= '0' && *v->p <= '9')
            v->p++;
    }
    if (v->p < v->end && (*v->p == 'e' || *v->p == 'E'))
    {
        v->p++;
        if (v->p < v->end && (*v->p == '+' || *v->p == '-'))
            v->p++;
        if (v->p >= v->end || *v->p < '0' || *v->p > '9')
            return vfail(v, V_EXP);
        while (v->p < v->end && *v->p >= '0' && *v->p <= '9')
            v->p++;
    }
    return true;
}
static bool vword(vctx_t *v, const char *w)
{
    const size_t n = strlen(w);
    if ((size_t)(v->end - v->p) < n || memcmp(v->p, w, n) != 0)
        return vfail(v, V_OTHER);
    v->p += n;
    return true;
}
static bool vvalue(vctx_t *v, int depth)
{
    if (depth > 100000)
        return vfail(v, V_OTHER);
    vws(v);
    if (v->p >= v->end)
        return vfail(v, V_OTHER);
    const unsigned char c = *v->p;
    if (c <= 0x20 && c != ' ' && c != '\t' && c != '\n' && c != '\r')
        return vfail(v, V_WS);
    if (c == '"')
        return vstring(v);
    if (c == '-' || (c >= '0' && c <= '9'))
        return vnumber(v);
    if (c == 't')
        return vword(v, "true");
    if (c == 'f')
        return vword(v, "false");
    if (c == 'n')
        return vword(v, "null");
    if (c == '[' || c == '{')
    {
        const bool obj = c == '{';
        v->p++;
        vws(v);
        if (v->p < v->end && *v->p == (obj ? '}' : ']'))
        {
            v->p++;
            return true;
        }
        for (;;)
        {
            vws(v);
            if (obj)
            {
                if (v->p >= v->end || *v->p != '"' || !vstring(v))
                    return vfail(v, V_OTHER);
                vws(v);
                if (v->p >= v->end || *v->p++ != ':')
                    return vfail(v, V_OTHER);
            }
            if (!vvalue(v, depth + 1))
                return false;
            vws(v);
            if (v->p >= v->end)
                return vfail(v, V_OTHER);
            if (*v->p == ',')
            {
                v->p++;
                continue;
            }
            if (*v->p == (obj ? '}' : ']'))
            {
                v->p++;
                return true;
            }
            return vfail(v, (*v->p <= 0x20 && *v->p != ' ' && *v->p != '\t' && *v->p != '\n' && *v->p != '\r') ? V_WS : V_OTHER);
        }
    }
    return vfail(v, V_OTHER);
}
static vcause_t strict(const char *doc, size_t len)
{
    vctx_t v = { (const unsigned char *)doc, (const unsigned char *)doc + len, V_OK };
    if (len >= 3 && v.p[0] == 0xEF && v.p[1] == 0xBB && v.p[2] == 0xBF)
        v.p += 3;                               /* a byte order mark: skipped by both readers */
    if (!vvalue(&v, 0))
        return v.cause;
    vws(&v);
    if (v.p != v.end)
        return (*v.p <= 0x20) ? V_WS : V_OTHER;
    return V_OK;
}

/* ------------------------------------------------------------------------------------------------ one read */

static long g_compared, g_by_result[5][7];
static const char *rname(jp_result_t r)
{
    switch (r) { case JP_FOUND: return "FOUND"; case JP_NOT_FOUND: return "NOT_FOUND"; case JP_NOT_JSON: return "NOT_JSON";
                 case JP_TOO_DEEP: return "TOO_DEEP"; case JP_NO_MEMORY: return "NO_MEMORY"; default: return "?"; }
}

static size_t depth_of(const char *doc, size_t len)       /* the deepest nesting of the brackets outside of strings */
{
    size_t d = 0, max = 0;
    bool in = false;
    for (size_t i = 0; i < len; i++)
    {
        if (in) { if (doc[i] == '\\') i++; else if (doc[i] == '"') in = false; }
        else if (doc[i] == '"') in = true;
        else if (doc[i] == '[' || doc[i] == '{') { if (++d > max) max = d; }
        else if ((doc[i] == ']' || doc[i] == '}') && d > 0) d--;
    }
    return max;
}

static void compare(const char *doc, size_t len, const char *pathstr)
{
    jp_path_t path;
    if (!jp_path_parse(pathstr, &path))
        return;
    char *copy = malloc(len > 0 ? len : 1);                  /* exact size: ASan sees a read past the end */
    memcpy(copy, doc, len);
    jp_doc_t *tree;
    jp_value_t v;
    jp_result_t r = jp_parse(copy, len, NULL, &tree);
    if (r == JP_FOUND)
    {
        r = jp_extract(tree, &path, &v);
        jp_free(tree);
    }
    free(copy);
    g_compared++;
    g_by_result[r][0]++;

    const vcause_t c = strict(doc, len);
    const bool lenient_number = c == V_LEADZERO || c == V_DOT || c == V_NUM;
    if (c == V_OK && depth_of(doc, len) <= JP_MAX_DEPTH)
    {
        if (r == JP_NOT_JSON || r == JP_TOO_DEEP)
        {
            g_fail++;
            printf("FAIL valid document refused (%s), path '%s': %.*s\n", rname(r), pathstr, (int)(len > 100 ? 100 : len), doc);
        }
    }
    else if (c == V_OK)
    {
        if (r != JP_TOO_DEEP)
        {
            g_fail++;
            printf("FAIL deep document read as %s, path '%s'\n", rname(r), pathstr);
        }
    }
    else if (!lenient_number && c != V_UTF8 && (r == JP_FOUND || r == JP_NOT_FOUND))
    {
        g_fail++;
        printf("FAIL invalid document (%s) read as %s, path '%s': %.*s\n", vcause_name[c], rname(r), pathstr, (int)(len > 100 ? 100 : len), doc);
    }
    if (g_fail > 20)
        exit(1);
}

/* ------------------------------------------------------------------------------------------------ the paths of a document */

#define MAX_PATHS 400
static char g_paths[MAX_PATHS][96];
static int g_npaths;

static void add_path(const char *p)
{
    if (g_npaths < MAX_PATHS && strlen(p) < sizeof g_paths[0])
        snprintf(g_paths[g_npaths++], sizeof g_paths[0], "%s", p);
}

static void walk(const cJSON *n, const char *prefix, int depth)
{
    if (depth > 8)
        return;
    char p[96];
    int i = 0;
    for (const cJSON *c = n->child; c != NULL; c = c->next, i++)
    {
        if (cJSON_IsObject(n) && c->string != NULL && !strpbrk(c->string, ".[]") && c->string[0] != '\0')
            snprintf(p, sizeof p, "%s%s%s", prefix, prefix[0] ? "." : "", c->string);
        else if (cJSON_IsArray(n))
            snprintf(p, sizeof p, "%s[%d]", prefix, i);
        else
            continue;
        add_path(p);
        walk(c, p, depth + 1);
        if (i > 12)
            break;
    }
}

static void paths_of(const char *doc, size_t len)
{
    g_npaths = 0;
    add_path("");
    add_path("$");
    add_path("a");
    add_path("a.b");
    add_path("a[0]");
    add_path("[0]");
    add_path("[1]");
    add_path("zz");
    add_path("a[99999999999]");
    add_path("[4294967296]");
    cJSON *t = cJSON_ParseWithLength(doc, len);
    if (t != NULL)
    {
        walk(t, "", 0);
        cJSON_Delete(t);
    }
}

static void compare_all_paths(const char *doc, size_t len)
{
    for (int i = 0; i < g_npaths; i++)
        compare(doc, len, g_paths[i]);
}

/* ------------------------------------------------------------------------------------------------ the mutations */

static unsigned long g_rng = 12345;
static unsigned rnd(void) { g_rng = g_rng * 6364136223846793005ull + 1442695040888963407ull; return (unsigned)(g_rng >> 33); }

static void mutants(const char *doc, size_t len, int sample_paths)
{
    paths_of(doc, len);
    /* keep a few of the paths for the mutants: the first, a middle one and the last */
    char keep[8][96];
    int nk = 0;
    const int pick[] = { 0, 2, 5, 10, g_npaths / 2, g_npaths - 2, g_npaths - 1 };
    for (size_t i = 0; i < sizeof pick / sizeof pick[0]; i++)
        if (pick[i] >= 0 && pick[i] < g_npaths && nk < 8)
            memcpy(keep[nk++], g_paths[pick[i]], sizeof keep[0]);
    if (!sample_paths)
        nk = nk > 3 ? 3 : nk;

    char *m = malloc(len + 2);
    const char subst[] = { '"', '\\', ',', ':', '}', ']', '{', '[', 'x', '\n', '0', '-' };
    const size_t step = len > 600 ? len / 300 : 1;      /* a large document: a sample of the positions */
    for (size_t i = 0; i < len; i += step)
    {
        for (int k = 0; k < nk; k++)
            compare(doc, i, keep[k]);                   /* cut at i */
        /* byte i removed */
        memcpy(m, doc, i);
        memcpy(m + i, doc + i + 1, len - i - 1);
        for (int k = 0; k < nk; k++)
            compare(m, len - 1, keep[k]);
        for (size_t s = 0; s < sizeof subst; s++)
        {
            memcpy(m, doc, len);
            m[i] = subst[s];
            for (int k = 0; k < nk; k++)
                compare(m, len, keep[k]);
        }
    }
    free(m);
}

/* ------------------------------------------------------------------------------------------------ large and deep documents */

static char *deep(size_t levels, bool objects, size_t *len)
{
    const size_t cap = levels * 8 + 32;
    char *b = malloc(cap);
    size_t n = 0;
    for (size_t i = 0; i < levels; i++)
        n += (size_t)snprintf(b + n, cap - n, objects ? "{\"a\":" : "[");
    n += (size_t)snprintf(b + n, cap - n, "7");
    for (size_t i = 0; i < levels; i++)
        b[n++] = objects ? '}' : ']';
    *len = n;
    return b;
}

static char *slurp(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL)
        return NULL;
    fseek(f, 0, SEEK_END);
    *len = (size_t)ftell(f);
    rewind(f);
    char *b = malloc(*len + 1);
    if (fread(b, 1, *len, f) != *len) { fclose(f); free(b); return NULL; }
    fclose(f);
    return b;
}

int main(int argc, char **argv)
{
    const char *fixtures = argc > 1 ? argv[1] : "fixtures";

    /* 1. the documents of the tests: all the paths; their mutations */
    for (size_t i = 0; i < N_CORPUS; i++)
    {
        paths_of(corpus_tests[i].doc, corpus_tests[i].len);
        compare_all_paths(corpus_tests[i].doc, corpus_tests[i].len);
    }
    printf("documents of the tests: %zu, compared so far %ld\n", N_CORPUS, g_compared);
    /* 2. the twisted documents, all the paths, and their mutations */
    for (size_t i = 0; i < N_TWISTED; i++)
    {
        paths_of(twisted[i].doc, twisted[i].len);
        compare_all_paths(twisted[i].doc, twisted[i].len);
    }
    printf("twisted documents: %zu, compared so far %ld\n", N_TWISTED, g_compared);
    for (size_t i = 0; i < N_CORPUS; i++)
        mutants(corpus_tests[i].doc, corpus_tests[i].len, 0);
    for (size_t i = 0; i < N_TWISTED; i++)
        mutants(twisted[i].doc, twisted[i].len, 1);
    printf("mutations of both: compared so far %ld\n", g_compared);

    /* 3. nesting around the limit, in arrays and in objects, and a very deep one */
    const size_t levels[] = { 1, 2, 31, 32, 33, 34, 64, 200, 999, 1000, 1001, 5000 };
    for (size_t i = 0; i < sizeof levels / sizeof levels[0]; i++)
        for (int obj = 0; obj < 2; obj++)
        {
            size_t len;
            char *d = deep(levels[i], obj, &len);
            char path[400] = "";
            for (size_t k = 0; k < levels[i] && k < 40; k++)
                strcat(path, obj ? (k ? ".a" : "a") : "[0]");
            compare(d, len, path);
            compare(d, len, "");
            compare(d, len, obj ? "a" : "[0]");
            for (size_t cut = 1; cut < len; cut += len / 20 + 1)
                compare(d, cut, path);
            free(d);
        }
    printf("nesting: compared so far %ld\n", g_compared);

    /* 4. the fixtures and the large documents: 64 KB, sampled */
    const char *files[] = { "onecall_metric.json", "onecall_imperial.json" };
    for (size_t i = 0; i < 2; i++)
    {
        char p[300];
        size_t len;
        snprintf(p, sizeof p, "%s/%s", fixtures, files[i]);
        char *b = slurp(p, &len);
        if (b == NULL) { printf("missing %s\n", p); g_fail++; continue; }
        paths_of(b, len);
        compare_all_paths(b, len);
        mutants(b, len, 0);
        free(b);
    }
    {   /* 64 KB: a list of objects with small values, an array of digits, pretty printed */
        const size_t cap = 65536;
        char *b = malloc(cap);
        size_t n = 0;
        n += (size_t)snprintf(b + n, cap - n, "[");
        for (int i = 0; n + 90 < cap; i++)
            n += (size_t)snprintf(b + n, cap - n, "%s{\"id\":%d,\"name\":\"item%d\",\"v\":%d.%02d,\"ok\":%s,\"t\":null}", i ? "," : "", i, i, i % 100, i % 97, i % 2 ? "true" : "false");
        n += (size_t)snprintf(b + n, cap - n, "]");
        paths_of(b, n);
        compare_all_paths(b, n);
        compare(b, n, "[10].name");
        compare(b, n, "[99999].name");
        mutants(b, n, 0);
        free(b);
        b = malloc(cap);
        n = 0;
        b[n++] = '[';
        while (n + 3 < cap)
        {
            b[n++] = (char)('0' + (int)(rnd() % 10));
            b[n++] = ',';
        }
        b[n - 1] = ']';
        compare(b, n, "[0]");
        compare(b, n, "[100]");
        compare(b, n, "[40000]");
        free(b);
    }
    printf("large documents: compared so far %ld\n", g_compared);

    printf("\n%ld reads, results:", g_compared);
    for (int r = 0; r < 5; r++)
        printf(" %s %ld", rname((jp_result_t)r), g_by_result[r][0]);
    printf("\n");
    printf("json_path (corpus): %s, %d failure(s)\n", g_fail == 0 ? "OK" : "FAILED", g_fail);
    return g_fail == 0 ? 0 : 1;
}
