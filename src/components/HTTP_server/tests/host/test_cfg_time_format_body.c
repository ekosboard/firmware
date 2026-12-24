/* Host test of the body of POST /api/system/config/time-format (cfg_time_format_body.c, cJSON only): what is accepted, what the
 * 400 says, and that nothing leaks or overflows on hostile bodies. (The access rule of the route is in
 * ota/tests/host/test_ota_session.c with the other routes that need the token.) */
#include "cfg_time_format_body.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define MSG_JSON    "Invalid JSON"
#define MSG_TF "time_format must be \"24h\" or \"12h\""

static void accepts(const char *body, time_format_t want)
{
    time_format_t d = (want == TIME_FORMAT_24H) ? TIME_FORMAT_12H : TIME_FORMAT_24H;
    const char *why = NULL;
    bool ok = cfg_time_format_body_parse(body, strlen(body), &d, &why);
    CHECK(ok && d == want, "accepted: %s", body);
}

static void refuses(const char *body, const char *msg)
{
    time_format_t d = TIME_FORMAT_12H;
    const char *why = NULL;
    bool ok = cfg_time_format_body_parse(body, strlen(body), &d, &why);
    CHECK(!ok, "refused: %s", body);
    CHECK(d == TIME_FORMAT_12H, "out untouched: %s", body);
    CHECK(why != NULL && strcmp(why, msg) == 0, "message for %s: %s", body, why ? why : "(null)");
}

static void test_good(void)
{
    accepts("{\"time_format\":\"12h\"}", TIME_FORMAT_12H);
    accepts("{\"time_format\":\"24h\"}", TIME_FORMAT_24H);
    accepts("  {\n \"time_format\" : \"12h\" \n}  ", TIME_FORMAT_12H);
    /* the keys of a later version, and a key before ours, are ignored */
    accepts("{\"timeout_ms\":600000,\"time_format\":\"12h\"}", TIME_FORMAT_12H);
    accepts("{\"time_format\":\"24h\",\"other\":\"x\"}", TIME_FORMAT_24H);
    accepts("{\"time_format\":\"12h\",\"time_format\":\"24h\"}", TIME_FORMAT_12H);   /* cJSON keeps the first */
}

static void test_refused(void)
{
    refuses("{}", MSG_TF);
    refuses("{\"time_format\":null}", MSG_TF);
    refuses("{\"time_format\":1}", MSG_TF);
    refuses("{\"time_format\":true}", MSG_TF);
    refuses("{\"time_format\":\"\"}", MSG_TF);
    refuses("{\"time_format\":\"36h\"}", MSG_TF);
    refuses("{\"time_format\":\"12\"}", MSG_TF);        /* not 12h */
    refuses("{\"time_format\":\"24\"}", MSG_TF);
    refuses("{\"time_format\":\"24H\"}", MSG_TF);         /* unknown value: 400, nothing stored */
    refuses("{\"time_format\":\"12H\"}", MSG_TF);
    refuses("{\"time_format\":\"12h \"}", MSG_TF);
    refuses("{\"TIME_FORMAT\":\"12h\"}", MSG_TF);       /* keys are case sensitive, like the rest of the API */
    refuses("{\"format\":\"12h\"}", MSG_TF);
    refuses("{\"time_format\":{\"a\":\"12h\"}}", MSG_JSON);  /* nested: two braces */
    refuses("{\"time_format\":[\"12h\"]}", MSG_JSON);
    refuses("[\"12h\"]", MSG_JSON);
    refuses("\"12h\"", MSG_JSON);
    refuses("12h", MSG_JSON);
    refuses("", MSG_JSON);
    refuses("{", MSG_JSON);
    refuses("{\"time_format\":\"12h\"", MSG_JSON);
    refuses("{\"time_format\":\"12h\"}}", MSG_JSON);
    refuses("{\"time_format\":12h}", MSG_JSON);
    refuses("null", MSG_JSON);
    refuses("12", MSG_JSON);
}

static void test_hostile(void)
{
    /* deep nesting never reaches the parser of cJSON (more than one brace, or a bracket) */
    char *deep = malloc(2001);
    memset(deep, '{', 2000);
    deep[2000] = '\0';
    refuses(deep, MSG_JSON);
    memset(deep, '[', 2000);
    refuses(deep, MSG_JSON);
    free(deep);

    /* a long value is a refused value, not a crash */
    char big[300];
    memcpy(big, "{\"time_format\":\"", 16);
    memset(big + 16, 'a', 200);
    memcpy(big + 216, "\"}", 3);
    refuses(big, MSG_TF);

    /* a body that carries a NUL: the C parser stops there, and what is before is read */
    time_format_t d = TIME_FORMAT_24H;
    const char *why = NULL;
    char with_nul[] = "{\"time_format\":\"12h\"}\0{{{{";
    CHECK(cfg_time_format_body_parse(with_nul, sizeof(with_nul) - 1, &d, &why) == false, "braces after the NUL count: refused");
    char cut[] = "{\"time_format\":\"1\02h\"}";
    d = TIME_FORMAT_24H;
    CHECK(!cfg_time_format_body_parse(cut, sizeof(cut) - 1, &d, &why), "a NUL inside the value cuts the body: refused");

    /* every prefix of a good body is refused, never a crash */
    const char *good = "{\"time_format\":\"12h\"}";
    size_t n = strlen(good);
    for (size_t i = 0; i < n; i++)
    {
        char p[64];
        memcpy(p, good, i);
        p[i] = '\0';
        d = TIME_FORMAT_24H;
        CHECK(!cfg_time_format_body_parse(p, i, &d, &why), "prefix of %zu bytes", i);
    }
}

int main(void)
{
    test_good();
    test_refused();
    test_hostile();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
