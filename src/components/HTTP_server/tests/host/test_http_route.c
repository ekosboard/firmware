/* Host test of http_route.c and of the access table (http_auth_policy.c): the route is the path of the request target, the query
 * string and the fragment are not part of it. Pure C. */
#include "http_auth_policy.h"
#include "http_route.h"

#include <stdio.h>
#include <string.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("  FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void test_path_len(void)
{
    CHECK(http_uri_path_len(NULL) == 0, "NULL");
    CHECK(http_uri_path_len("") == 0, "empty");
    CHECK(http_uri_path_len("/a") == 2, "plain");
    CHECK(http_uri_path_len("/a?") == 2, "empty query");
    CHECK(http_uri_path_len("/a?x=1") == 2, "query");
    CHECK(http_uri_path_len("/a#f") == 2, "fragment");
    CHECK(http_uri_path_len("/a?x=1#f") == 2, "query and fragment");
    CHECK(http_uri_path_len("/a#f?x") == 2, "'#' before '?'");
    CHECK(http_uri_path_len("?x") == 0, "query only");
    CHECK(http_uri_path_len("/a/b?/c/d") == 4, "a path inside the query is not the path");
}

static void test_is(void)
{
    const char *r = "/api/system/config/ping";
    CHECK(http_uri_is("/api/system/config/ping", r), "exact");
    CHECK(http_uri_is("/api/system/config/ping?x=1", r), "query ignored");
    CHECK(http_uri_is("/api/system/config/ping?", r), "empty query ignored");
    CHECK(http_uri_is("/api/system/config/ping#x", r), "fragment ignored");
    CHECK(!http_uri_is("/api/system/config/ping/", r), "trailing slash is another route");
    CHECK(!http_uri_is("/api/system/config/pin", r), "shorter");
    CHECK(!http_uri_is("/api/system/config/pingx", r), "longer");
    CHECK(!http_uri_is("/api/system/config/ping/x?y", r), "deeper");
    CHECK(!http_uri_is("/API/system/config/ping", r), "case counts");
    CHECK(!http_uri_is("/api/system/config/ping%3Fx", r), "an escaped '?' is part of the name");
    CHECK(!http_uri_is("/api/system/ota/start?/api/system/config/ping", r), "the route named in the query is not the route");
    CHECK(!http_uri_is(NULL, r) && !http_uri_is(r, NULL) && !http_uri_is(NULL, NULL), "NULL");
    CHECK(http_uri_is("", "") && http_uri_is("?x", ""), "empty route");
}

static void test_prefix(void)
{
    const char *p = "/api/ui/screens/layout";
    CHECK(http_uri_has_prefix("/api/ui/screens/layout", p), "exact");
    CHECK(http_uri_has_prefix("/api/ui/screens/layout?screen=1", p), "query");
    CHECK(http_uri_has_prefix("/api/ui/screens/layout/", p), "slash");
    CHECK(http_uri_has_prefix("/api/ui/screens/layoutx", p), "the old strncmp() took this too");
    CHECK(!http_uri_has_prefix("/api/ui/screens/layou", p), "shorter");
    CHECK(!http_uri_has_prefix("/api/ui/screens?/api/ui/screens/layout", p), "the prefix named in the query is not a prefix");
    CHECK(!http_uri_has_prefix(NULL, p) && !http_uri_has_prefix(p, NULL), "NULL");
}

static void test_policy(void)
{
    static const char *const open_get[] = { "/api/system/config/ping", "/api/system/config/device-info", "/api/system/wifi/scan" };
    for (size_t i = 0; i < sizeof(open_get) / sizeof(open_get[0]); i++)
    {
        char uri[160];
        CHECK(http_auth_policy_for(open_get[i], HTTP_AUTH_METHOD_GET) == HTTP_AUTH_OPEN, "GET %s open", open_get[i]);
        snprintf(uri, sizeof(uri), "%s?x=1", open_get[i]);
        CHECK(http_auth_policy_for(uri, HTTP_AUTH_METHOD_GET) == HTTP_AUTH_OPEN, "GET %s open", uri);
        snprintf(uri, sizeof(uri), "%s#x", open_get[i]);
        CHECK(http_auth_policy_for(uri, HTTP_AUTH_METHOD_GET) == HTTP_AUTH_OPEN, "GET %s open", uri);
        snprintf(uri, sizeof(uri), "%s/", open_get[i]);
        CHECK(http_auth_policy_for(uri, HTTP_AUTH_METHOD_GET) == HTTP_AUTH_TOKEN_REQUIRED, "GET %s needs the token", uri);
        snprintf(uri, sizeof(uri), "%sx?y=1", open_get[i]);
        CHECK(http_auth_policy_for(uri, HTTP_AUTH_METHOD_GET) == HTTP_AUTH_TOKEN_REQUIRED, "GET %s needs the token", uri);
        CHECK(http_auth_policy_for(open_get[i], HTTP_AUTH_METHOD_POST) == HTTP_AUTH_TOKEN_REQUIRED, "POST %s needs the token", open_get[i]);
        CHECK(http_auth_policy_for(open_get[i], HTTP_AUTH_METHOD_PUT) == HTTP_AUTH_TOKEN_REQUIRED, "PUT %s needs the token", open_get[i]);
        snprintf(uri, sizeof(uri), "%s?x=1", open_get[i]);
        CHECK(http_auth_policy_for(uri, HTTP_AUTH_METHOD_OTHER) == HTTP_AUTH_TOKEN_REQUIRED, "PATCH %s needs the token", uri);
    }
    /* what a query string must never open: a protected route, or a protected route named after an open one */
    static const char *const protected_uri[] = {
        "/api/system/config/auth?/api/system/config/ping",
        "/api/system/config/device-info/x?/api/system/config/device-info",
        "/api/system/wifi/credentials?/api/system/wifi/scan",
        "/api/system/ota/start?x=1",
        "/api/ui/widgets?/api/system/config/ping",
        "/api/ui/screens/layout?screen=1",
        "",
        "?",
    };
    for (size_t i = 0; i < sizeof(protected_uri) / sizeof(protected_uri[0]); i++)
        CHECK(http_auth_policy_for(protected_uri[i], HTTP_AUTH_METHOD_GET) == HTTP_AUTH_TOKEN_REQUIRED, "GET '%s' needs the token", protected_uri[i]);
    /* touch-wake (API 0.11.0): default deny, nothing in the table, a query string or a slash does not open it, whatever the method */
    static const char *const touch_wake_uri[] = {
        "/api/system/config/touch-wake", "/api/system/config/touch-wake?x=1", "/api/system/config/touch-wake#x",
        "/api/system/config/touch-wake/", "/api/system/config/touch-wake?/api/system/config/ping",
    };
    for (size_t i = 0; i < sizeof(touch_wake_uri) / sizeof(touch_wake_uri[0]); i++)
    {
        CHECK(http_auth_policy_for(touch_wake_uri[i], HTTP_AUTH_METHOD_GET) == HTTP_AUTH_TOKEN_REQUIRED, "GET '%s' needs the token", touch_wake_uri[i]);
        CHECK(http_auth_policy_for(touch_wake_uri[i], HTTP_AUTH_METHOD_POST) == HTTP_AUTH_TOKEN_REQUIRED, "POST '%s' needs the token", touch_wake_uri[i]);
        CHECK(http_auth_policy_for(touch_wake_uri[i], HTTP_AUTH_METHOD_PUT) == HTTP_AUTH_TOKEN_REQUIRED, "PUT '%s' needs the token", touch_wake_uri[i]);
        CHECK(http_auth_policy_for(touch_wake_uri[i], HTTP_AUTH_METHOD_OTHER) == HTTP_AUTH_TOKEN_REQUIRED, "PATCH '%s' needs the token", touch_wake_uri[i]);
    }
    CHECK(http_uri_is("/api/system/config/touch-wake?x=1", "/api/system/config/touch-wake"), "the route is the path");
    CHECK(!http_uri_is("/api/system/config/touch-wake/", "/api/system/config/touch-wake") && !http_uri_is("/api/system/config/touch-wakes", "/api/system/config/touch-wake"), "no other path is the route");
    CHECK(http_auth_policy_for(NULL, HTTP_AUTH_METHOD_GET) == HTTP_AUTH_TOKEN_REQUIRED, "NULL");
}

int main(void)
{
    test_path_len();
    test_is();
    test_prefix();
    test_policy();
    printf("http_route: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
