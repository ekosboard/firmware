/* Host test of http_validate.c (pure C): the screen number, the Wi-Fi lengths, the host name. */
#include "http_validate.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("  FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define MAX_SCREEN 3

static void number_ok(double v, int expect)
{
    uint8_t id = 99;
    CHECK(http_screen_id_from_number(v, MAX_SCREEN, &id), "number %g accepted", v);
    CHECK(id == expect, "number %g gives %d (got %d)", v, expect, id);
}

static void number_refused(double v)
{
    uint8_t id = 99;
    CHECK(!http_screen_id_from_number(v, MAX_SCREEN, &id), "number %g refused", v);
    CHECK(id == 99, "number %g: the output is left alone", v);
}

static void test_number(void)
{
    number_ok(0, 0); number_ok(1, 1); number_ok(2, 2); number_ok(2.0, 2); number_ok(-0.0, 0);
    number_refused(3);          /* MAX_SCREEN is a count */
    number_refused(4);
    number_refused(-1);
    number_refused(1.5);
    number_refused(0.5);
    number_refused(2.0000001);
    number_refused(256);        /* the cast made it screen 0 */
    number_refused(257);        /* the audit: screen 1 */
    number_refused(513);
    number_refused(-255);       /* uint8_t: 1 */
    number_refused(-256);
    number_refused(4294967297.0);
    number_refused(1e300);
    number_refused(-1e300);
    number_refused(INFINITY);
    number_refused(-INFINITY);
    number_refused(NAN);
    uint8_t id;
    CHECK(!http_screen_id_from_number(1, MAX_SCREEN, NULL), "NULL out");
    CHECK(!http_screen_id_from_number(0, 0, &id) && !http_screen_id_from_number(0, 256, &id), "max out of range");
    CHECK(http_screen_id_from_number(254, 255, &id) && id == 254, "max 255");
    /* every double near the boundaries, against a direct statement of the rule */
    for (int i = -300; i < 600; i++)
        for (int f = 0; f < 3; f++)
        {
            double v = i + (f == 1 ? 0.5 : f == 2 ? 1e-9 : 0.0);
            int expect = (f == 0 && i >= 0 && i < MAX_SCREEN);
            CHECK(http_screen_id_from_number(v, MAX_SCREEN, &id) == (expect != 0), "sweep %g", v);
        }
}

static void query_ok(const char *t, int expect)
{
    uint8_t id = 99;
    CHECK(http_screen_id_from_query(t, MAX_SCREEN, &id), "query '%s' accepted", t);
    CHECK(id == expect, "query '%s' gives %d (got %d)", t, expect, id);
}

static void query_refused(const char *t)
{
    uint8_t id = 99;
    CHECK(!http_screen_id_from_query(t, MAX_SCREEN, &id), "query '%s' refused", t);
    CHECK(id == 99, "query '%s': the output is left alone", t);
}

static void test_query(void)
{
    query_ok("0", 0); query_ok("1", 1); query_ok("2", 2); query_ok("00", 0); query_ok("002", 2);
    query_refused("3");
    query_refused("");
    query_refused("256");       /* uint8_t cast: screen 0 */
    query_refused("257");
    query_refused("-254");      /* strtoul() wrapped it to 2 */
    query_refused("-1");
    query_refused("+1");
    query_refused(" 1");
    query_refused("1 ");
    query_refused("0x1");
    query_refused("1.5");
    query_refused("1e0");
    query_refused("abc");
    query_refused("1a");
    query_refused("0003");      /* more than 3 digits */
    query_refused("99999999999999999999");
    query_refused("4294967297");
    query_refused("\xd9\xa1");  /* an Arabic-Indic digit */
    uint8_t id;
    CHECK(!http_screen_id_from_query(NULL, MAX_SCREEN, &id), "NULL text");
    CHECK(!http_screen_id_from_query("1", MAX_SCREEN, NULL), "NULL out");
    CHECK(!http_screen_id_from_query("1", 0, &id) && !http_screen_id_from_query("1", 256, &id), "max out of range");
    /* every 1 to 3 digit string against the rule */
    char t[16];
    for (int v = 0; v < 1000; v++)
    {
        snprintf(t, sizeof(t), "%d", v);
        CHECK(http_screen_id_from_query(t, MAX_SCREEN, &id) == (v < MAX_SCREEN), "sweep '%s'", t);
        snprintf(t, sizeof(t), "%03d", v);
        CHECK(http_screen_id_from_query(t, MAX_SCREEN, &id) == (v < MAX_SCREEN), "sweep '%s'", t);
    }
}

static void wifi_case(size_t ssid_len, size_t pass_len, int expect_ok, const char *expect_why)
{
    char ssid[200], pass[200];
    memset(ssid, 'a', ssid_len); ssid[ssid_len] = '\0';
    memset(pass, 'p', pass_len); pass[pass_len] = '\0';
    const char *why = NULL;
    int ok = http_wifi_credentials_check(ssid, pass, &why);
    CHECK(ok == expect_ok, "ssid %zu, password %zu: %d", ssid_len, pass_len, ok);
    if (!expect_ok)
        CHECK(why != NULL && strstr(why, expect_why) != NULL, "ssid %zu, password %zu: the reason names '%s'", ssid_len, pass_len, expect_why);
}

static void test_wifi(void)
{
    wifi_case(1, 8, 1, NULL);
    wifi_case(31, 63, 1, NULL);
    wifi_case(32, 64, 1, NULL);        /* the longest valid network passes, both at once */
    wifi_case(32, 0, 1, NULL);
    wifi_case(0, 0, 1, NULL);          /* empty values were never refused here */
    wifi_case(0, 64, 1, NULL);
    wifi_case(33, 8, 0, "ssid");
    wifi_case(33, 65, 0, "ssid");      /* the ssid is named first */
    wifi_case(100, 8, 0, "ssid");
    wifi_case(5, 65, 0, "password");
    wifi_case(32, 65, 0, "password");
    wifi_case(5, 150, 0, "password");
    /* bytes, not characters: 11 three-byte characters are 33 bytes */
    const char *utf8_33 = "\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac";
    const char *utf8_30 = "\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac\xe2\x82\xac";
    CHECK(strlen(utf8_33) == 33 && !http_wifi_credentials_check(utf8_33, "x", NULL), "33 bytes of UTF-8 refused (why may be NULL)");
    CHECK(strlen(utf8_30) == 30 && http_wifi_credentials_check(utf8_30, "x", NULL), "30 bytes of UTF-8 accepted");
    const char *why = NULL;
    CHECK(!http_wifi_credentials_check(NULL, "x", &why) && !http_wifi_credentials_check("x", NULL, &why), "NULL");
}

static void test_hostname(void)
{
    char h[64];
    for (size_t n = 0; n < 50; n++)
    {
        memset(h, 'h', n); h[n] = '\0';
        CHECK(http_hostname_check(h) == (n <= 31), "hostname of %zu bytes", n);
    }
    CHECK(!http_hostname_check(NULL), "NULL");
}

int main(void)
{
    test_number();
    test_query();
    test_wifi();
    test_hostname();
    printf("http_validate: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
