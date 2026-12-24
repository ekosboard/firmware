/* Host test of json_limits.c (the depth bound of the bodies, no ESP-IDF, cJSON only). Two builds (run.sh):
 *  - plain: the scan on hand-written cases, and json_parse_limited() at JSON_DEPTH_MAX with the default cJSON;
 *  - -DTEST_DIFFERENTIAL, with cJSON.c compiled with a nesting limit of TEST_LIMIT (-DCJSON_NESTING_LIMIT=6): the real parser
 *    tells where it gives up, and for a valid document the scan and cJSON must agree on "deeper than the limit" at every depth,
 *    strings full of brackets and quotes included. The scan must never say "within" for a body the parser would recurse
 *    into more deeply than the bound. */
#include "json_limits.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef TEST_LIMIT
#define TEST_LIMIT 6
#endif

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("  FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#ifdef TEST_DIFFERENTIAL
static uint32_t rng = 12345;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }

/* strings that are hard for a bracket counter */
static const char *const STRINGS[] = {
    "\"plain\"", "\"[[[[[[[[[[[[[[[[[[[[\"", "\"{{{{{{{{{{{{{{{{{{{{\"", "\"\\\"[[[[[[[[[[[[\"", "\"\\\\\"", "\"\\\\\\\"{{{{\"",
    "\"]]]]}}}}\"", "\"\\u005b\\u007b\"", "\"\"", "\"a\\nb\"", "\"\\\\\\\\\"",
};
#define NSTR (sizeof(STRINGS) / sizeof(STRINGS[0]))

/* A valid document whose deepest nesting is exactly `depth` (>= 1). */
static void gen(char *out, size_t cap, int depth)
{
    size_t n = 0;
    #define PUT(s) do { n += (size_t)snprintf(out + n, cap - n, "%s", (s)); } while (0)
    int *kind = malloc(sizeof(int) * (size_t)depth);
    for (int i = 0; i < depth; i++)
    {
        kind[i] = rnd() & 1;
        if (kind[i])
        {
            PUT("{\"k\":");
            PUT(STRINGS[rnd() % NSTR]);
            PUT(",\"k2\":");
        }
        else
        {
            PUT("[");
            PUT(STRINGS[rnd() % NSTR]);
            PUT(",");
        }
    }
    PUT(STRINGS[rnd() % NSTR]);
    for (int i = depth - 1; i >= 0; i--)
    {
        if (i < depth - 1 && (rnd() & 1))   /* a sibling container next to the nested one: it must not add depth (not in the innermost one) */
        {
            PUT(kind[i] ? ",\"k3\":[]" : ",{}");
        }
        PUT(kind[i] ? "}" : "]");
    }
    free(kind);
    #undef PUT
}
#endif

int main(void)
{
#ifndef TEST_DIFFERENTIAL
    /* the simple cases */
    CHECK(!json_depth_within(NULL, 4), "NULL is false");
    CHECK(json_depth_within("", 0), "empty text, limit 0");
    CHECK(json_depth_within("123", 0), "a scalar has no depth");
    CHECK(json_depth_within("{}", 1) && !json_depth_within("{}", 0), "{} is one level");
    CHECK(json_depth_within("[[]]", 2) && !json_depth_within("[[]]", 1), "[[]] is two levels");
    CHECK(json_depth_within("[{},{},{}]", 2) && !json_depth_within("[{},{},{}]", 1), "siblings do not add up");
    CHECK(json_depth_within("{\"a\":\"[[[[[[[[[[\"}", 1), "brackets in a string do not count");
    CHECK(json_depth_within("{\"a\":\"\\\"[[[[[[[[[[\"}", 1), "an escaped quote does not end the string");
    CHECK(json_depth_within("{\"a\":\"\\\\\",\"b\":[]}", 2) && !json_depth_within("{\"a\":\"\\\\\",\"b\":[[]]}", 2), "an escaped backslash does end the escape");
    CHECK(!json_depth_within("{\"a\":\"x\",\"b\":[[[]]]}", 3), "unclosed or not, the count is of what is open at once");
    CHECK(json_depth_within("]]]]}}}}", 0), "closers alone never go below zero");
    CHECK(json_depth_within("]]]][", 1) && !json_depth_within("]]]][[", 1), "closers do not give credit for later openers");
    CHECK(json_depth_within("{\"a\":\"abc\\", 1), "an escape at the very end does not read past the NUL");
    CHECK(json_depth_within("\"[[[[[[[[[[[[[[[[", 0), "an unterminated string hides what is after it");

    /* JSON_DEPTH_MAX through json_parse_limited() */
    {
        char *deep = malloc(2 * 4000 + 1), *ok = malloc(2 * 4000 + 1);
        for (int i = 0; i < 4000; i++) { deep[i] = '['; deep[4000 + i] = ']'; }
        deep[8000] = '\0';
        CHECK(json_parse_limited(deep) == NULL, "4000 levels are refused");
        memset(ok, 0, 2 * 4000 + 1);
        for (int i = 0; i < JSON_DEPTH_MAX; i++) { ok[i] = '['; ok[JSON_DEPTH_MAX + i] = ']'; }
        cJSON *r = json_parse_limited(ok);
        CHECK(r != NULL, "JSON_DEPTH_MAX levels are parsed");
        cJSON_Delete(r);
        char *over = malloc(2 * (size_t)(JSON_DEPTH_MAX + 1) + 1);
        for (int i = 0; i <= JSON_DEPTH_MAX; i++) { over[i] = '['; over[JSON_DEPTH_MAX + 1 + i] = ']'; }
        over[2 * (JSON_DEPTH_MAX + 1)] = '\0';
        CHECK(json_parse_limited(over) == NULL, "JSON_DEPTH_MAX + 1 levels are refused");
        free(over); free(deep); free(ok);
        CHECK(json_parse_limited("not json") == NULL, "not JSON");
        CHECK(json_parse_limited(NULL) == NULL, "NULL");
        cJSON *obj = json_parse_limited("{\"a\":1} trailing text");
        CHECK(obj != NULL, "text after the value is ignored like cJSON_Parse() did");
        cJSON_Delete(obj);
    }

#else
    /* the real parser, with a nesting limit of TEST_LIMIT, against the scan */
    for (int depth = 1; depth <= TEST_LIMIT + 4; depth++)
    {
        for (int round = 0; round < 400; round++)
        {
            char text[8192];
            gen(text, sizeof(text), depth);
            cJSON *r = cJSON_Parse(text);
            bool parsed = (r != NULL);
            cJSON_Delete(r);
            bool within = json_depth_within(text, TEST_LIMIT);
            CHECK(parsed == (depth <= TEST_LIMIT), "depth %d: cJSON (limit %d) parsed=%d: %s", depth, TEST_LIMIT, parsed, text);
            CHECK(within == (depth <= TEST_LIMIT), "depth %d: scan within=%d (limit %d): %s", depth, within, TEST_LIMIT, text);
            if (failures > 10)
                goto done;
        }
    }
    /* truncations of valid documents: whatever cJSON does with them, the scan never says "within" of more levels than there are */
    for (int round = 0; round < 300; round++)
    {
        char text[8192];
        int depth = 1 + (int)(rnd() % (TEST_LIMIT + 4));
        gen(text, sizeof(text), depth);
        size_t len = strlen(text);
        for (size_t cut = 0; cut <= len; cut++)
        {
            char saved = text[cut];
            text[cut] = '\0';
            bool within = json_depth_within(text, TEST_LIMIT);
            cJSON *r = cJSON_Parse(text);
            /* if the scan says deeper than the limit, nothing deeper than the limit may be parsed; if cJSON parsed it, the scan agreed */
            CHECK(!(r != NULL && !within), "cut at %zu of a depth %d document parsed but the scan refused: %s", cut, depth, text);
            cJSON_Delete(r);
            text[cut] = saved;
        }
        if (failures > 10)
            goto done;
    }

#endif
    goto done;
done:
    printf("test_json_limits: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
