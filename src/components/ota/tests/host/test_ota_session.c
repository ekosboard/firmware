/* Host test of the bookkeeping of an OTA session (ota_session.c): the rules ota_context.c relies on so that a
 * failed update never blocks the next one, and the error code the API reports. Also the access rule of the OTA
 * routes (http_auth_policy.c): the abort route needs the token like the others. */
#include "ota_session.h"
#include "http_auth_policy.h"

#include <stdio.h>
#include <string.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void test_codes(void)
{
    CHECK(ota_failure_code(OTA_FAIL_NONE) == NULL, "NONE has no code");
    CHECK(strcmp(ota_failure_code(OTA_FAIL_TIMEOUT), "TIMEOUT") == 0, "TIMEOUT");
    CHECK(strcmp(ota_failure_code(OTA_FAIL_WRITE_ERROR), "WRITE_ERROR") == 0, "WRITE_ERROR");
    CHECK(strcmp(ota_failure_code(OTA_FAIL_COMMIT_REFUSED), "COMMIT_REFUSED") == 0, "COMMIT_REFUSED");
    CHECK(strcmp(ota_failure_code(OTA_FAIL_ABORTED), "ABORTED") == 0, "ABORTED");
    CHECK(ota_failure_code((ota_failure_t)99) == NULL, "unknown value has no code");
}

static void test_initial(void)
{
    ota_session_t s;
    ota_session_init(&s);
    CHECK(!s.in_progress && !s.committed, "starts closed");
    CHECK(ota_session_can_start(&s), "a start is possible");
    CHECK(s.failure == OTA_FAIL_NONE && s.failure_seq == 0 && s.session_seq == 0, "no history");
    CHECK(!ota_session_expire(&s, 1000000), "nothing to expire");
    CHECK(!ota_session_failed(&s, OTA_FAIL_ABORTED), "abort with no session changes nothing");
    CHECK(s.failure == OTA_FAIL_NONE && s.failure_seq == 0, "still no failure");
}

static void test_normal_flow(void)
{
    ota_session_t s;
    ota_session_init(&s);
    ota_session_opened(&s, 1000, 8192, "app-1");
    CHECK(s.in_progress && s.total == 8192 && s.offset == 0 && s.session_seq == 1, "opened");
    CHECK(!ota_session_can_start(&s), "a live session refuses a start");
    CHECK(ota_session_offset_ok(&s, 0), "offset 0 expected");
    CHECK(!ota_session_offset_ok(&s, 4096), "offset 4096 refused");
    ota_session_wrote(&s, 4096, 2000);
    CHECK(s.offset == 4096 && s.last_activity_ms == 2000, "chunk counted");
    CHECK(ota_session_offset_ok(&s, 4096) && !ota_session_offset_ok(&s, 0), "next offset follows");
    ota_session_committed(&s);
    CHECK(!s.in_progress && s.committed && s.offset == 4096, "committed keeps the offset for the status");
    CHECK(s.failure == OTA_FAIL_NONE && s.failure_seq == 0, "no failure");
    CHECK(ota_session_can_start(&s), "a start after a commit is possible (restart pending)");
    CHECK(!ota_session_offset_ok(&s, 4096), "no write once committed");
}

static void test_timeout(void)
{
    ota_session_t s;
    ota_session_init(&s);
    ota_session_opened(&s, 10000, 100, "x");
    ota_session_wrote(&s, 10, 12000);
    CHECK(!ota_session_expire(&s, 12000 + OTA_SESSION_STALE_MS - 1), "59.999 s: still alive");
    CHECK(s.in_progress, "open");
    CHECK(ota_session_idle_ms(&s, 12000 + 5000) == 5000, "idle time");
    CHECK(OTA_SESSION_STALE_MS == 60000, "the window is 60 s");
    CHECK(!ota_session_expire(&s, 12000 + 30000), "30 s of silence (a bad Wi-Fi of the app) does not end the session");
    CHECK(s.in_progress, "still open at 30 s");
    CHECK(ota_session_expire(&s, 12000 + OTA_SESSION_STALE_MS), "60 s: given up, not before");
    CHECK(!s.in_progress && s.failure == OTA_FAIL_TIMEOUT && s.failure_seq == 1, "TIMEOUT recorded");
    CHECK(s.offset == 0 && s.total == 0 && s.session_id[0] == '\0', "session emptied");
    CHECK(ota_session_can_start(&s), "a new start works");
    CHECK(!ota_session_expire(&s, 99999999), "no second expiry");
    CHECK(s.failure_seq == 1, "failure counted once");
    CHECK(ota_session_idle_ms(&s, 99999999) == 0, "no idle time without a session");
}

/* The case that blocked a client before: same session id, or none, after a stall */
static void test_retry_after_failure(void)
{
    ota_failure_t causes[] = { OTA_FAIL_TIMEOUT, OTA_FAIL_WRITE_ERROR, OTA_FAIL_COMMIT_REFUSED, OTA_FAIL_ABORTED };
    for (unsigned i = 0; i < sizeof(causes) / sizeof(causes[0]); i++)
    {
        ota_session_t s;
        ota_session_init(&s);
        ota_session_opened(&s, 0, 1000, "");
        ota_session_wrote(&s, 100, 10);
        CHECK(ota_session_failed(&s, causes[i]), "cause %u ends the session", i);
        CHECK(s.failure == causes[i] && s.failure_seq == 1, "cause %u kept", i);
        CHECK(ota_session_can_start(&s), "cause %u: a start works at once", i);
        CHECK(!ota_session_failed(&s, OTA_FAIL_ABORTED), "cause %u: failing twice changes nothing", i);
        CHECK(s.failure == causes[i] && s.failure_seq == 1, "cause %u still the first one", i);
        ota_session_opened(&s, 50000, 1000, "");
        CHECK(s.failure == OTA_FAIL_NONE, "cause %u: the next accepted start clears the error", i);
        CHECK(s.last_failure == causes[i], "cause %u: the cause stays readable for the screen after the start", i);
        CHECK(s.failure_seq == 1 && s.session_seq == 2, "cause %u: counters", i);
        CHECK(ota_session_offset_ok(&s, 0), "cause %u: offset back to 0", i);
    }
}

static void test_failure_kept_until_start(void)
{
    ota_session_t s;
    ota_session_init(&s);
    ota_session_opened(&s, 0, 0, NULL);
    CHECK(ota_session_failed(&s, OTA_FAIL_COMMIT_REFUSED), "refused");
    /* a refused start (battery, flash) does not touch the session: nothing is called, the error stays */
    CHECK(s.failure == OTA_FAIL_COMMIT_REFUSED, "error stays while nobody starts");
    CHECK(!ota_session_expire(&s, 1000000000), "the idle clock does not rewrite it");
    CHECK(s.failure == OTA_FAIL_COMMIT_REFUSED, "still COMMIT_REFUSED");
}

static void test_commit_then_failure_history(void)
{
    ota_session_t s;
    ota_session_init(&s);
    ota_session_opened(&s, 0, 10, "a");
    ota_session_failed(&s, OTA_FAIL_WRITE_ERROR);
    ota_session_opened(&s, 100, 10, "b");
    ota_session_committed(&s);
    CHECK(s.committed && s.failure == OTA_FAIL_NONE, "a good session after a failed one carries no error");
    CHECK(s.failure_seq == 1 && s.session_seq == 2, "counters");
    ota_session_opened(&s, 200, 10, "c");
    CHECK(!s.committed, "a new session is not committed");
}

static void test_session_id(void)
{
    ota_session_t s;
    char long_id[80];
    memset(long_id, 'a', sizeof(long_id) - 1);
    long_id[sizeof(long_id) - 1] = '\0';
    ota_session_init(&s);
    ota_session_opened(&s, 0, 0, long_id);
    CHECK(strlen(s.session_id) == OTA_SESSION_ID_LEN - 1, "id truncated, terminated");
    ota_session_opened(&s, 0, 0, NULL);
    CHECK(s.session_id[0] == '\0', "no id");
}

static void test_auth_rule(void)
{
    static const char *const routes[] = {
        "/api/system/ota/info", "/api/system/ota/start", "/api/system/ota/upload", "/api/system/ota/status",
        "/api/system/ota/commit", "/api/system/ota/abort", "/api/system/ota/reboot",
        /* not OTA, but the same rule: a setting of the board needs the token (default deny, nothing to add to the table) */
        "/api/system/config/session", "/api/system/config/time-format", "/api/system/config/time",
    };
    for (unsigned i = 0; i < sizeof(routes) / sizeof(routes[0]); i++)
    {
        CHECK(http_auth_policy_for(routes[i], HTTP_AUTH_METHOD_POST) == HTTP_AUTH_TOKEN_REQUIRED, "POST %s needs the token", routes[i]);
        CHECK(http_auth_policy_for(routes[i], HTTP_AUTH_METHOD_GET) == HTTP_AUTH_TOKEN_REQUIRED, "GET %s needs the token", routes[i]);
        CHECK(http_auth_policy_for(routes[i], HTTP_AUTH_METHOD_OTHER) == HTTP_AUTH_TOKEN_REQUIRED, "OTHER %s needs the token", routes[i]);
    }
    CHECK(http_auth_policy_for("/api/system/ota/abort?x=1", HTTP_AUTH_METHOD_POST) == HTTP_AUTH_TOKEN_REQUIRED, "query string: default");
    CHECK(http_auth_policy_for("/api/system/config/ping", HTTP_AUTH_METHOD_GET) == HTTP_AUTH_OPEN, "ping stays open");
}

int main(void)
{
    test_codes();
    test_initial();
    test_normal_flow();
    test_timeout();
    test_retry_after_failure();
    test_failure_kept_until_start();
    test_commit_then_failure_history();
    test_session_id();
    test_auth_rule();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
