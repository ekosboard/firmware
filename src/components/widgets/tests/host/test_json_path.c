/* Host test of json_path.c (path syntax, the reader on a cJSON tree, the checks around it). Built by run-json.sh. */
#include "json_path.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failed;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static bool path_ok(const char *s, size_t steps)
{
    jp_path_t p;
    return jp_path_parse(s, &p) && p.count == steps;
}

static bool path_bad(const char *s)
{
    jp_path_t p;
    return !jp_path_parse(s, &p);
}

/* a document is parsed from a copy of exact size: the parse writes in it, and ASan sees a read past its end */
static jp_result_t get(const char *doc, const char *path, jp_value_t *v)
{
    jp_path_t p;
    if (!jp_path_parse(path, &p))
        return (jp_result_t)99;
    const size_t n = strlen(doc);
    char *c = malloc(n ? n : 1);
    memcpy(c, doc, n);
    jp_doc_t *t;
    jp_result_t r = jp_parse(c, n, NULL, &t);
    if (r == JP_FOUND)
    {
        r = jp_extract(t, &p, v);
        jp_free(t);
    }
    free(c);
    return r;
}

static jp_result_t read_buf(char *b, size_t len, const jp_path_t *p, jp_value_t *v)
{
    jp_doc_t *t;
    jp_result_t r = jp_parse(b, len, NULL, &t);
    if (r == JP_FOUND)
    {
        r = jp_extract(t, p, v);
        jp_free(t);
    }
    return r;
}

static bool is_text(const char *doc, const char *path, const char *want)
{
    jp_value_t v;
    return get(doc, path, &v) == JP_FOUND && v.type == JP_STRING && strcmp(v.text, want) == 0;
}

static bool is_num(const char *doc, const char *path, double want)
{
    jp_value_t v;
    return get(doc, path, &v) == JP_FOUND && v.type == JP_NUMBER && v.number == want;
}

static void test_path_syntax(void)
{
    CHECK(path_ok("", 0));
    CHECK(path_ok("$", 0));
    CHECK(path_ok("   ", 0));
    CHECK(path_ok("a", 1));
    CHECK(path_ok("a.b.c", 3));
    CHECK(path_ok("a.b[0].c", 4));
    CHECK(path_ok("$.a.b[0].c", 4));
    CHECK(path_ok("$[0]", 1));
    CHECK(path_ok("$[0][1]", 2));
    CHECK(path_ok("[0].a", 2));
    CHECK(path_ok("a[0][1].b", 4));
    CHECK(path_ok("  attributes.friendly_name  ", 2));
    CHECK(path_ok("sensors[12].temp-c", 3));
    CHECK(path_ok("with space.b", 2));
    CHECK(path_ok("a.b.c.d.e.f.g.h.i.j.k.l", JP_MAX_STEPS));
    CHECK(path_bad("a.b.c.d.e.f.g.h.i.j.k.l.m"));
    CHECK(path_bad("a."));
    CHECK(path_bad(".a"));
    CHECK(path_bad("a..b"));
    CHECK(path_bad("$."));
    CHECK(path_bad("$a"));
    CHECK(path_bad("a[]"));
    CHECK(path_bad("a[x]"));
    CHECK(path_bad("a[-1]"));
    CHECK(path_bad("a[0"));
    CHECK(path_bad("a0]"));
    CHECK(path_bad("a[0]b"));
    CHECK(path_bad("a[0]."));
    CHECK(path_bad("a[1234567890]"));
    CHECK(path_bad("a['b']"));
    CHECK(path_ok("a[123456789]", 2));

    jp_path_t p;
    CHECK(jp_path_parse("$.a.b[7].c", &p) && p.count == 4);
    CHECK(!p.step[0].is_index && p.step[0].key_len == 1 && p.step[0].key[0] == 'a');
    CHECK(p.step[2].is_index && p.step[2].index == 7);
    CHECK(!p.step[3].is_index && p.step[3].key_len == 1 && p.step[3].key[0] == 'c');
    CHECK(jp_path_parse(NULL, &p) && p.count == 0);
}

static void test_scalars(void)
{
    jp_value_t v;
    CHECK(is_num("{\"a\":{\"b\":[10,20,{\"c\":3.5}]}}", "a.b[2].c", 3.5));
    CHECK(is_num("{\"a\":{\"b\":[10,20,{\"c\":3.5}]}}", "$.a.b[1]", 20));
    CHECK(is_num("{\"a\":{\"b\":[10,20,{\"c\":3.5}]}}", "a.b[0]", 10));
    CHECK(is_num("42", "", 42));
    CHECK(is_num("-0.5e-3", "$", -0.5e-3));
    CHECK(is_num("[1,[2,3],4]", "[1][1]", 3));
    CHECK(is_num("[1,[2,3],4]", "[2]", 4));
    CHECK(is_text("\"hello\"", "", "hello"));
    CHECK(is_text("{\"state\":\"21.5\",\"attributes\":{\"friendly_name\":\"Living room\"}}", "state", "21.5"));
    CHECK(is_text("{\"state\":\"21.5\",\"attributes\":{\"friendly_name\":\"Living room\"}}", "attributes.friendly_name", "Living room"));
    CHECK(get("{\"a\":true}", "a", &v) == JP_FOUND && v.type == JP_BOOL && v.boolean);
    CHECK(get("{\"a\":false}", "a", &v) == JP_FOUND && v.type == JP_BOOL && !v.boolean);
    CHECK(get("{\"a\":null}", "a", &v) == JP_FOUND && v.type == JP_NULL);
    CHECK(get("{\"a\":{\"x\":1}}", "a", &v) == JP_FOUND && v.type == JP_OBJECT);
    CHECK(get("{\"a\":[1,2]}", "a", &v) == JP_FOUND && v.type == JP_ARRAY);
    CHECK(get("{\"a\":{}}", "a", &v) == JP_FOUND && v.type == JP_OBJECT);
    CHECK(get("{\"a\":[]}", "a", &v) == JP_FOUND && v.type == JP_ARRAY);
    CHECK(get("[]", "", &v) == JP_FOUND && v.type == JP_ARRAY);
    CHECK(get("  \n\t{ \"a\" : [ 1 , 2 ] }\r\n ", "a[1]", &v) == JP_FOUND && v.number == 2);
    CHECK(is_num("\xEF\xBB\xBF{\"a\":1}", "a", 1));                 /* UTF-8 byte order mark */
    CHECK(is_num("{\"a\":1,\"a\":2}", "a", 1));                      /* the first one wins */
    CHECK(is_num("{\"a\":{\"b\":1},\"a\":{\"b\":2}}", "a.b", 1));
    CHECK(is_num("{\"x\":[{\"a\":1},{\"a\":2},{\"a\":3}]}", "x[2].a", 3));
    CHECK(is_num("{\"temp-c\":7,\"with space\":8}", "with space", 8));
    CHECK(is_num("{\"\":5}", "", 5) == false);                       /* the root is an object here */
    CHECK(get("{\"a\":1}", "$.a", &v) == JP_FOUND);
    /* a number of many digits is kept whole up to 63 characters */
    /* cJSON has no limit of 63 characters for a number (the one-pass reader had) */
    CHECK(get("{\"a\":123456789012345678901234567890123456789012345678901234567890123}", "a", &v) == JP_FOUND && v.type == JP_NUMBER);
    CHECK(get("{\"a\":1234567890123456789012345678901234567890123456789012345678901234}", "a", &v) == JP_FOUND && v.type == JP_NUMBER);
}

static void test_not_found(void)
{
    jp_value_t v;
    CHECK(get("{\"a\":1}", "b", &v) == JP_NOT_FOUND);
    CHECK(get("{\"a\":1}", "a.b", &v) == JP_NOT_FOUND);              /* a number has no key */
    CHECK(get("{\"a\":1}", "a[0]", &v) == JP_NOT_FOUND);
    CHECK(get("{\"a\":[1]}", "a.b", &v) == JP_NOT_FOUND);            /* a key on an array */
    CHECK(get("{\"a\":[1]}", "a[1]", &v) == JP_NOT_FOUND);
    CHECK(get("{\"a\":{\"0\":1}}", "a[0]", &v) == JP_NOT_FOUND);     /* an index on an object */
    CHECK(get("[1,2]", "a", &v) == JP_NOT_FOUND);
    CHECK(get("{\"a\":1}", "A", &v) == JP_NOT_FOUND);                /* case matters */
    CHECK(get("{\"ab\":1}", "a", &v) == JP_NOT_FOUND);               /* the whole key, not a prefix */
    CHECK(get("{\"a\":1}", "ab", &v) == JP_NOT_FOUND);
    CHECK(get("{}", "a", &v) == JP_NOT_FOUND);
    CHECK(get("{\"a\":null}", "a.b", &v) == JP_NOT_FOUND);
    CHECK(get("{\"a\":\"x\"}", "a.b", &v) == JP_NOT_FOUND);
    CHECK(get("{\"a\":{\"b\":1}}", "a.b.c", &v) == JP_NOT_FOUND);
    /* a key that does not fit in the key buffer never matches (and is no error) */
    char longkey[200];
    memset(longkey, 'k', sizeof longkey);
    longkey[sizeof longkey - 1] = '\0';
    char doc[400];
    snprintf(doc, sizeof doc, "{\"%s\":1}", longkey);
    CHECK(get(doc, longkey, &v) == JP_NOT_FOUND);
}

static void test_escapes(void)
{
    CHECK(is_text("{\"a\":\"x\\ny\\t\\\"q\\\"\\\\\\/\"}", "a", "x\ny\t\"q\"\\/"));
    CHECK(is_text("{\"a\":\"caf\\u00e9\"}", "a", "caf\xC3\xA9"));
    CHECK(is_text("{\"a\":\"\\u20AC\"}", "a", "\xE2\x82\xAC"));
    CHECK(is_text("{\"a\":\"\\uD83D\\uDE00\"}", "a", "\xF0\x9F\x98\x80"));       /* a surrogate pair */
    CHECK(is_text("{\"a\":\"\\uD83Dx\"}", "a", "\xEF\xBF\xBD" "x"));            /* a lone high surrogate */
    CHECK(is_text("{\"a\":\"\\uDE00\"}", "a", "\xEF\xBF\xBD"));                  /* a lone low surrogate */
    CHECK(is_text("{\"a\":\"a\\u0000b\"}", "a", "a b"));                         /* NUL does not end the text */
    CHECK(is_text("{\"a\":\"d\xC3\xA9j\xC3\xA0\"}", "a", "d\xC3\xA9j\xC3\xA0")); /* UTF-8 as it comes */
    CHECK(is_text("{\"a\":\"\"}", "a", ""));
    /* an escaped key is compared decoded */
    CHECK(is_num("{\"a\\u0062\":5}", "ab", 5));
    CHECK(is_num("{\"a\\\"b\":5}", "a\"b", 5));
    /* a long string is cut on a character */
    char doc[400];
    char *q = doc;
    q += sprintf(q, "{\"a\":\"");
    for (int i = 0; i < 80; i++)
        q += sprintf(q, "\xC3\xA9");                                              /* 160 bytes */
    sprintf(q, "\"}");
    jp_value_t v;
    CHECK(get(doc, "a", &v) == JP_FOUND && v.truncated && strlen(v.text) <= JP_TEXT_MAX - 1 && strlen(v.text) % 2 == 0);
    CHECK(strlen(v.text) == JP_TEXT_MAX - 2);                                     /* 95 bytes fit: 47 characters, 94 bytes */
    for (size_t i = 0; i + 1 < strlen(v.text); i += 2)
        CHECK((unsigned char)v.text[i] == 0xC3 && (unsigned char)v.text[i + 1] == 0xA9);
    /* a long string with a \u escape at the cut: the whole character is dropped, never half of it */
    q = doc;
    q += sprintf(q, "{\"a\":\"");
    for (int i = 0; i < JP_TEXT_MAX - 3; i++)
        *q++ = 'x';
    q += sprintf(q, "\\u20ac\"}");
    CHECK(get(doc, "a", &v) == JP_FOUND && v.truncated && strlen(v.text) == JP_TEXT_MAX - 3);
    /* exactly full is not truncated */
    q = doc;
    q += sprintf(q, "{\"a\":\"");
    for (int i = 0; i < JP_TEXT_MAX - 1; i++)
        *q++ = 'y';
    sprintf(q, "\"}");
    CHECK(get(doc, "a", &v) == JP_FOUND && !v.truncated && strlen(v.text) == JP_TEXT_MAX - 1);
}

static void test_not_json(void)
{
    static const char *bad[] = {
        "", "   ", "{", "}", "[", "]", "{\"a\"", "{\"a\":", "{\"a\":1", "{\"a\":1,", "{\"a\":1,}", "[1,]", "[,1]", "[1 2]", "{\"a\" 1}",
        "{a:1}", "{'a':1}", "{\"a\":+1}", "{\"a\":.5}", "{\"a\":1e}", "{\"a\":1e+}", "{\"a\":-}", "{\"a\":--1}",
        "{\"a\":tru}", "{\"a\":truex}", "{\"a\":nul}", "{\"a\":NaN}", "{\"a\":Infinity}", "{\"a\":\"x}", "{\"a\":\"\\x\"}",
        "{\"a\":\"\\u12\"}", "{\"a\":\"\\u12G4\"}", "{\"a\":\"line\nbreak\"}", "{\"a\":\"x\x1f\"}", "{\"a\":1} x", "{\"a\":1}{\"b\":2}", "1 2", "true false",
        "<html><body>Not found</body></html>", "OK", "null x", "{\"a\":[1,2}", "{\"a\":{\"b\":1]}", "[1,2}", "{\"a\":1]", "]", "{,}",
        "{\"a\":1,,\"b\":2}", "{\"a\":}", "{:1}", "{\"a\"::1}", "[\"a\":1]", "\"abc", "\"a\\", "{\"a\":\"\\uD83D\\u\"}",
    };
    jp_value_t v;
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
    {
        jp_result_t r = get(bad[i], "", &v);
        if (r != JP_NOT_JSON)
        {
            printf("FAIL not JSON expected, got %d: %s\n", (int)r, bad[i]);
            failed++;
        }
        checks++;
        r = get(bad[i], "a", &v);                                  /* the path found before the error does not matter */
        if (r != JP_NOT_JSON)
        {
            printf("FAIL not JSON expected with a path, got %d: %s\n", (int)r, bad[i]);
            failed++;
        }
        checks++;
    }
    /* cJSON reads a number with strtod: 01 and 5. are accepted, with the value that was meant (the one-pass reader refused them) */
    CHECK(is_num("{\"a\":01}", "a", 1) && is_num("{\"a\":5.}", "a", 5));
    CHECK(get("{\"a\":1,\"b\":", "a", &v) == JP_NOT_JSON);         /* found, then cut: no value */
    CHECK(get("{\"a\":1,\"b\":2} junk", "a", &v) == JP_NOT_JSON);
    {
        jp_doc_t *t = (jp_doc_t *)1;
        CHECK(jp_parse(NULL, 0, NULL, &t) == JP_NOT_JSON && t == NULL);
    }

    /* valid, but unusual */
    CHECK(get("{\"a\":\"x\x7f\"}", "a", &v) == JP_FOUND);                 /* DEL is not a control character of JSON */
    CHECK(get("{\"a\":1e5}", "a", &v) == JP_FOUND);
    CHECK(get("{\"a\":-0}", "a", &v) == JP_FOUND);
    CHECK(get("{\"a\":0.0}", "a", &v) == JP_FOUND);
    CHECK(get("{\"a\":1E+2}", "a", &v) == JP_FOUND);
    CHECK(get("[[],{},[{}],[[]]]", "", &v) == JP_FOUND);
    CHECK(get("\"x\"", "", &v) == JP_FOUND);
    CHECK(get("null", "", &v) == JP_FOUND && v.type == JP_NULL);
    CHECK(get("true", "", &v) == JP_FOUND && v.boolean);
}

static void test_depth(void)
{
    char doc[256];
    jp_value_t v;
    /* depth JP_MAX_DEPTH is allowed, one more is refused */
    size_t n = 0;
    for (int i = 0; i < JP_MAX_DEPTH; i++)
        doc[n++] = '[';
    for (int i = 0; i < JP_MAX_DEPTH; i++)
        doc[n++] = ']';
    doc[n] = '\0';
    CHECK(get(doc, "", &v) == JP_FOUND);
    n = 0;
    for (int i = 0; i < JP_MAX_DEPTH + 1; i++)
        doc[n++] = '[';
    for (int i = 0; i < JP_MAX_DEPTH + 1; i++)
        doc[n++] = ']';
    doc[n] = '\0';
    CHECK(get(doc, "", &v) == JP_TOO_DEEP);
    /* 100 000 levels: refused at the 33rd, before cJSON (which would recurse) sees them */
    char *big = malloc(100001);
    memset(big, '[', 100000);
    big[100000] = '\0';
    CHECK(get(big, "[0][0]", &v) == JP_TOO_DEEP);
    free(big);
}

static void test_big_document(void)
{
    /* 64 KB of array of objects, the target at the end */
    const size_t cap = 70000;
    char *doc = malloc(cap);
    char *q = doc;
    q += sprintf(q, "{\"items\":[");
    int n = 0;
    while ((size_t)(q - doc) < 64 * 1024 - 100)
    {
        n++;
        q += sprintf(q, "%s{\"id\":%d,\"name\":\"item %d\",\"ok\":true}", n > 1 ? "," : "", n, n);
    }
    q += sprintf(q, "],\"last\":\"the end\"}");
    jp_value_t v;
    CHECK(read_buf(doc, (size_t)(q - doc), &(jp_path_t){ .count = 0 }, &v) == JP_FOUND && v.type == JP_OBJECT);
    jp_path_t p;
    CHECK(jp_path_parse("last", &p) && read_buf(doc, (size_t)(q - doc), &p, &v) == JP_FOUND && strcmp(v.text, "the end") == 0);
    CHECK(jp_path_parse("items[3].name", &p) && read_buf(doc, (size_t)(q - doc), &p, &v) == JP_FOUND && strcmp(v.text, "item 4") == 0);
    free(doc);
}

/* The reader never reads outside the buffer it is given, whatever the document: every prefix of a document, and
 * documents mutated at random, are given in a buffer that is exactly their size (ASan sees an overrun). */
static void test_robust(void)
{
    static const char *docs[] = {
        "{\"state\":\"21.5\",\"attributes\":{\"unit\":\"\\u00b0C\",\"list\":[1,2.5e3,-4,true,null,\"x\"]},\"a\":[{\"b\":[[]]}]}",
        "[\"\\uD83D\\uDE00\",{\"k\":\"v\"},123,false]",
        "  {\"a\" : { \"b\" : [ 1 , { \"c\" : \"d\" } ] } }  ",
    };
    static const char *paths[] = { "", "state", "attributes.list[1]", "attributes.list[5]", "a[0].b[0]", "a.b[1].c", "[0]", "[1].k" };
    jp_path_t pp[sizeof(paths) / sizeof(paths[0])];
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); i++)
        CHECK(jp_path_parse(paths[i], &pp[i]));
    unsigned seed = 12345;
    for (size_t d = 0; d < sizeof(docs) / sizeof(docs[0]); d++)
    {
        const size_t len = strlen(docs[d]);
        for (size_t cut = 0; cut <= len; cut++)
        {
            char *b = malloc(cut ? cut : 1);
            memcpy(b, docs[d], cut);
            for (size_t i = 0; i < sizeof(pp) / sizeof(pp[0]); i++)
            {
                jp_value_t v;
                jp_result_t r = read_buf(b, cut, &pp[i], &v);
                if (cut < len && r != JP_NOT_JSON)
                {
                    /* a prefix of an object or an array is never a whole document; only the document "…" cut inside the last blanks */
                    if (!(docs[d][cut] == ' ' || docs[d][cut] == '\n' || docs[d][cut] == '\r' || docs[d][cut] == '\t'))
                    {
                        checks++;
                        failed++;
                        printf("FAIL prefix of %zu bytes of doc %zu accepted (%d)\n", cut, d, (int)r);
                    }
                }
            }
            free(b);
        }
        for (int m = 0; m < 3000; m++)
        {
            char *b = malloc(len);
            memcpy(b, docs[d], len);
            const int flips = 1 + (int)(seed % 3);
            for (int f = 0; f < flips; f++)
            {
                seed = seed * 1103515245u + 12345u;
                b[(seed >> 8) % len] = (char)(seed >> 16);
            }
            seed = seed * 1103515245u + 12345u;
            const size_t l = len - (seed >> 8) % 3;
            for (size_t i = 0; i < sizeof(pp) / sizeof(pp[0]); i++)
            {
                jp_value_t v;
                (void)read_buf(b, l, &pp[i], &v);
            }
            free(b);
        }
    }
    CHECK(1);
}

static void test_utf8_trim(void)
{
    size_t n;
    n = 3; jp_utf8_trim_end("abc", &n); CHECK(n == 3);
    n = 0; jp_utf8_trim_end("", &n); CHECK(n == 0);
    n = 2; jp_utf8_trim_end("a\xC3", &n); CHECK(n == 1);
    n = 3; jp_utf8_trim_end("a\xC3\xA9", &n); CHECK(n == 3);
    n = 2; jp_utf8_trim_end("\xE2\x82", &n); CHECK(n == 0);
    n = 3; jp_utf8_trim_end("\xE2\x82\xAC", &n); CHECK(n == 3);
    n = 3; jp_utf8_trim_end("x\xE2\x82", &n); CHECK(n == 1);
    n = 3; jp_utf8_trim_end("\xF0\x9F\x98", &n); CHECK(n == 0);
    n = 4; jp_utf8_trim_end("\xF0\x9F\x98\x80", &n); CHECK(n == 4);
    n = 2; jp_utf8_trim_end("\x82\xAC", &n); CHECK(n == 0);
}

static void test_number_grammar(void)
{
    CHECK(jp_is_number("0", 1));
    CHECK(jp_is_number("-0", 2));
    CHECK(jp_is_number("12.5", 4));
    CHECK(jp_is_number("-3e10", 5));
    CHECK(jp_is_number("1.5E-3", 6));
    CHECK(!jp_is_number("", 0));
    CHECK(!jp_is_number("-", 1));
    CHECK(!jp_is_number("01", 2));
    CHECK(!jp_is_number("1.", 2));
    CHECK(!jp_is_number(".5", 2));
    CHECK(!jp_is_number("+1", 2));
    CHECK(!jp_is_number("1e", 2));
    CHECK(!jp_is_number("0x10", 4));
    CHECK(!jp_is_number("1 ", 2));
    CHECK(!jp_is_number("nan", 3));
    CHECK(!jp_is_number("1,5", 3));
}

int main(void)
{
    test_path_syntax();
    test_scalars();
    test_not_found();
    test_escapes();
    test_not_json();
    test_depth();
    test_big_document();
    test_robust();
    test_utf8_trim();
    test_number_grammar();
    printf("json_path: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
