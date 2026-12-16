/* Host test of the body of POST /api/system/config/session (cfg_session_body.c, cJSON only): what is accepted, what the
 * 400 says, and that nothing leaks or overflows on hostile bodies. (The access rule of the route is in
 * ota/tests/host/test_ota_session.c with the other routes that need the token.) */
#include "cfg_session_body.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define MSG_JSON    "Invalid JSON"
#define MSG_DISPLAY "display must be \"screen\" or \"silent\""

static void accepts(const char *body, config_session_display_t want)
{
    config_session_display_t d = (want == CONFIG_SESSION_SCREEN) ? CONFIG_SESSION_SILENT : CONFIG_SESSION_SCREEN;
    const char *why = NULL;
    bool ok = cfg_session_body_parse(body, strlen(body), &d, &why);
    CHECK(ok && d == want, "accepted: %s", body);
}

static void refuses(const char *body, const char *msg)
{
    config_session_display_t d = CONFIG_SESSION_SILENT;
    const char *why = NULL;
    bool ok = cfg_session_body_parse(body, strlen(body), &d, &why);
    CHECK(!ok, "refused: %s", body);
    CHECK(d == CONFIG_SESSION_SILENT, "out untouched: %s", body);
    CHECK(why != NULL && strcmp(why, msg) == 0, "message for %s: %s", body, why ? why : "(null)");
}

static void test_good(void)
{
    accepts("{\"display\":\"silent\"}", CONFIG_SESSION_SILENT);
    accepts("{\"display\":\"screen\"}", CONFIG_SESSION_SCREEN);
    accepts("  {\n \"display\" : \"silent\" \n}  ", CONFIG_SESSION_SILENT);
    /* the keys of a later version, and a key before ours, are ignored */
    accepts("{\"timeout_ms\":600000,\"display\":\"silent\"}", CONFIG_SESSION_SILENT);
    accepts("{\"display\":\"screen\",\"other\":\"x\"}", CONFIG_SESSION_SCREEN);
    accepts("{\"display\":\"silent\",\"display\":\"screen\"}", CONFIG_SESSION_SILENT);   /* cJSON keeps the first */
}

static void test_refused(void)
{
    refuses("{}", MSG_DISPLAY);
    refuses("{\"display\":null}", MSG_DISPLAY);
    refuses("{\"display\":1}", MSG_DISPLAY);
    refuses("{\"display\":true}", MSG_DISPLAY);
    refuses("{\"display\":\"\"}", MSG_DISPLAY);
    refuses("{\"display\":\"loud\"}", MSG_DISPLAY);         /* unknown value: 400, nothing stored */
    refuses("{\"display\":\"Silent\"}", MSG_DISPLAY);
    refuses("{\"display\":\"silent \"}", MSG_DISPLAY);
    refuses("{\"DISPLAY\":\"silent\"}", MSG_DISPLAY);       /* keys are case sensitive, like the rest of the API */
    refuses("{\"mode\":\"silent\"}", MSG_DISPLAY);
    refuses("{\"display\":{\"a\":\"silent\"}}", MSG_JSON);  /* nested: two braces */
    refuses("{\"display\":[\"silent\"]}", MSG_JSON);
    refuses("[\"silent\"]", MSG_JSON);
    refuses("\"silent\"", MSG_JSON);
    refuses("silent", MSG_JSON);
    refuses("", MSG_JSON);
    refuses("{", MSG_JSON);
    refuses("{\"display\":\"silent\"", MSG_JSON);
    refuses("{\"display\":\"silent\"}}", MSG_JSON);
    refuses("{\"display\":silent}", MSG_JSON);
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
    memcpy(big, "{\"display\":\"", 12);
    memset(big + 12, 'a', 200);
    memcpy(big + 212, "\"}", 3);
    refuses(big, MSG_DISPLAY);

    /* a body that carries a NUL: the C parser stops there, and what is before is read */
    config_session_display_t d = CONFIG_SESSION_SCREEN;
    const char *why = NULL;
    char with_nul[] = "{\"display\":\"silent\"}\0{{{{";
    CHECK(cfg_session_body_parse(with_nul, sizeof(with_nul) - 1, &d, &why) == false, "braces after the NUL count: refused");
    char cut[] = "{\"display\":\"si\0lent\"}";
    d = CONFIG_SESSION_SCREEN;
    CHECK(!cfg_session_body_parse(cut, sizeof(cut) - 1, &d, &why), "a NUL inside the value cuts the body: refused");

    /* every prefix of a good body is refused, never a crash */
    const char *good = "{\"display\":\"silent\"}";
    size_t n = strlen(good);
    for (size_t i = 0; i < n; i++)
    {
        char p[64];
        memcpy(p, good, i);
        p[i] = '\0';
        d = CONFIG_SESSION_SCREEN;
        CHECK(!cfg_session_body_parse(p, i, &d, &why), "prefix of %zu bytes", i);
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
