/* Host test of the body of POST /api/system/config/time and of the answers (cfg_time_body.c, cJSON and clock_source_core.c
 * only): what is accepted, what the 400 says, the JSON the board sends, and that nothing leaks or overflows on hostile
 * bodies. (The access rule of the route is in ota/tests/host/test_ota_session.c with the other routes that need the token.) */
#include "cfg_time_body.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define MSG_JSON    "Invalid JSON"
#define MSG_EPOCH   "epoch must be a number of seconds since 1970 (2026-01-01 to 2099-12-31)"

static void accepts(const char *body, double want)
{
    double e = -5;
    const char *why = NULL;
    bool ok = cfg_time_body_parse(body, strlen(body), &e, &why);
    CHECK(ok && e == want, "accepted: %s (got %.3f)", body, e);
}

static void refuses(const char *body, const char *msg)
{
    double e = -5;
    const char *why = NULL;
    bool ok = cfg_time_body_parse(body, strlen(body), &e, &why);
    CHECK(!ok, "refused: %s", body);
    CHECK(e == -5, "out untouched: %s", body);
    CHECK(why != NULL && strcmp(why, msg) == 0, "message for %s: %s", body, why ? why : "(null)");
}

static void test_good(void)
{
    accepts("{\"epoch\":1797768201}", 1797768201.0);
    accepts("{\"epoch\":1797768201.532}", 1797768201.532);
    accepts("{\"epoch\": 1.797768201e9}", 1797768201.0);
    accepts("  {\n \"epoch\" : 1797768201 \n}  ", 1797768201.0);
    accepts("{\"epoch\":1767225600}", 1767225600.0);                     /* 2026-01-01 00:00:00 UTC, included */
    accepts("{\"epoch\":4102444799}", 4102444799.0);                     /* the last second before 2100 */
    accepts("{\"epoch\":4102444799.999}", 4102444799.999);
    /* the keys of a later version, and a key before ours, are ignored */
    accepts("{\"tz\":\"UTC\",\"epoch\":1797768201}", 1797768201.0);
    accepts("{\"epoch\":1797768201,\"other\":\"x\"}", 1797768201.0);
    accepts("{\"epoch\":1797768201,\"epoch\":1800000000}", 1797768201.0);   /* cJSON keeps the first */
}

static void test_refused(void)
{
    refuses("{}", MSG_EPOCH);
    refuses("{\"epoch\":null}", MSG_EPOCH);
    refuses("{\"epoch\":true}", MSG_EPOCH);
    refuses("{\"epoch\":\"1797768201\"}", MSG_EPOCH);                    /* a string is not a number */
    refuses("{\"epoch\":\"\"}", MSG_EPOCH);
    refuses("{\"epoch\":1797768201532}", MSG_EPOCH);                     /* the same instant in milliseconds */
    refuses("{\"epoch\":1767225599}", MSG_EPOCH);                        /* the last second of 2025 */
    refuses("{\"epoch\":1767225599.999}", MSG_EPOCH);
    refuses("{\"epoch\":4102444800}", MSG_EPOCH);                        /* 2100-01-01 00:00:00 UTC, excluded */
    refuses("{\"epoch\":0}", MSG_EPOCH);
    refuses("{\"epoch\":-1}", MSG_EPOCH);
    refuses("{\"epoch\":-1797768201}", MSG_EPOCH);
    refuses("{\"epoch\":1e400}", MSG_EPOCH);                             /* an infinity once parsed */
    refuses("{\"epoch\":-1e400}", MSG_EPOCH);
    refuses("{\"epoch\":1e300}", MSG_EPOCH);
    refuses("{\"EPOCH\":1797768201}", MSG_EPOCH);                        /* keys are case sensitive, like the rest of the API */
    refuses("{\"time\":1797768201}", MSG_EPOCH);
    refuses("{\"epoch\":{\"a\":1797768201}}", MSG_JSON);                 /* nested: two braces */
    refuses("{\"epoch\":[1797768201]}", MSG_JSON);
    refuses("[1797768201]", MSG_JSON);
    refuses("1797768201", MSG_JSON);
    refuses("", MSG_JSON);
    refuses("{", MSG_JSON);
    refuses("{\"epoch\":1797768201", MSG_JSON);
    refuses("{\"epoch\":1797768201}}", MSG_JSON);
    refuses("{\"epoch\":1797768201} x", MSG_JSON);
    refuses("{\"epoch\":NaN}", MSG_JSON);
    refuses("{\"epoch\":0x6a2b5d09}", MSG_JSON);
    refuses("null", MSG_JSON);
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

    /* a long number is a refused or accepted number, not a crash */
    char big[300];
    memcpy(big, "{\"epoch\":", 9);
    memset(big + 9, '9', 200);
    memcpy(big + 209, "}", 2);
    refuses(big, MSG_EPOCH);
    memcpy(big, "{\"epoch\":", 9);
    memset(big + 9, '0', 100);
    memcpy(big + 109, "1797768201}", 12);
    accepts(big, 1797768201.0);

    /* a body that carries a NUL: the C parser stops there, and what is before is read */
    double e = -5;
    const char *why = NULL;
    char with_nul[] = "{\"epoch\":1797768201}\0{{{{";
    CHECK(cfg_time_body_parse(with_nul, sizeof(with_nul) - 1, &e, &why) == false, "braces after the NUL count: refused");
    char cut[] = "{\"epoch\":17977\0068201}";
    CHECK(!cfg_time_body_parse(cut, sizeof(cut) - 1, &e, &why), "a NUL inside the number cuts the body: refused");

    /* every prefix of a good body is refused, never a crash */
    const char *good = "{\"epoch\":1797768201.5}";
    size_t n = strlen(good);
    for (size_t i = 0; i < n; i++)
    {
        char p[64];
        memcpy(p, good, i);
        p[i] = '\0';
        CHECK(!cfg_time_body_parse(p, i, &e, &why), "prefix of %zu bytes", i);
    }
    CHECK(e == -5, "never written on a refusal");
}

static void prints(const clock_info_t *info, const bool *applied, const char *want)
{
    char *json = cfg_time_body_print(info, applied);
    CHECK(json != NULL && strcmp(json, want) == 0, "print: want %s, got %s", want, json ? json : "(null)");
    free(json);
}

static void test_print(void)
{
    clock_info_t none = { CLOCK_SOURCE_NONE, false, 0, 0, 0 };
    clock_info_t none_stale = { CLOCK_SOURCE_NONE, true, 99, 12345, 7 };      /* what a NONE carries is never sent */
    clock_info_t app = { CLOCK_SOURCE_APP, true, 5400, 1797768201, 532 };
    clock_info_t sntp = { CLOCK_SOURCE_SNTP, true, 312, 1797768201, 0 };
    clock_info_t sntp_unknown = { CLOCK_SOURCE_SNTP, false, 0, 1797768201, 999 };
    clock_info_t after2038 = { CLOCK_SOURCE_APP, true, 0, 3000000000LL, 0 };
    clock_info_t old = { CLOCK_SOURCE_SNTP, true, 86400LL * 400, 1797768201, 0 };
    const bool yes = true, no = false;

    /* GET */
    prints(&none, NULL, "{\"source\":\"none\"}");
    prints(&none_stale, NULL, "{\"source\":\"none\"}");
    prints(&app, NULL, "{\"source\":\"app\",\"epoch\":1797768201,\"age_s\":5400}");
    prints(&sntp, NULL, "{\"source\":\"sntp\",\"epoch\":1797768201,\"age_s\":312}");
    prints(&sntp_unknown, NULL, "{\"source\":\"sntp\",\"epoch\":1797768201}");
    prints(&after2038, NULL, "{\"source\":\"app\",\"epoch\":3000000000,\"age_s\":0}");
    prints(&old, NULL, "{\"source\":\"sntp\",\"epoch\":1797768201,\"age_s\":34560000}");
    /* POST: the same, plus `applied` */
    prints(&app, &yes, "{\"source\":\"app\",\"epoch\":1797768201,\"age_s\":5400,\"applied\":true}");
    prints(&sntp, &no, "{\"source\":\"sntp\",\"epoch\":1797768201,\"age_s\":312,\"applied\":false}");
    prints(&none, &no, "{\"source\":\"none\",\"applied\":false}");
}

int main(void)
{
    test_good();
    test_refused();
    test_hostile();
    test_print();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
