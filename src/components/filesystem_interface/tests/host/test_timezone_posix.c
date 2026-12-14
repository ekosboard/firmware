/* Host test of timezone_posix.c (pure C). Besides the accept/refuse table, every accepted zone is given to the host
 * libc (glibc: setenv + tzset + localtime_r) and its offsets on 2025-01-15 and 2025-07-15 are compared with the
 * expected ones: it checks that what the table calls "valid" is what a POSIX libc reads as written. */
#define _GNU_SOURCE
#include "timezone_posix.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct { const char *tz; int winter_s; int summer_s; } good_t;   /* offsets east of UTC, in seconds */

static const good_t good[] = {
    { "CET-1CEST,M3.5.0,M10.5.0/3",                 3600,  7200 },     /* Europe/Paris (the default) */
    { "GMT0BST,M3.5.0/1,M10.5.0",                   0,     3600 },     /* Europe/London */
    { "EST5EDT,M3.2.0,M11.1.0",                     -18000, -14400 },  /* America/New_York */
    { "PST8PDT,M3.2.0,M11.1.0",                     -28800, -25200 },
    { "JST-9",                                      32400, 32400 },    /* Asia/Tokyo */
    { "UTC0",                                       0,     0 },
    { "<+0530>-5:30",                               19800, 19800 },    /* Asia/Kolkata */
    { "<+0545>-5:45",                               20700, 20700 },    /* Asia/Kathmandu */
    { "<-03>3",                                     -10800, -10800 },  /* America/Sao_Paulo */
    { "AEST-10AEDT,M10.1.0,M4.1.0/3",               39600, 36000 },    /* Australia/Sydney: DST in January */
    { "NZST-12NZDT,M9.5.0,M4.1.0/3",                46800, 43200 },
    { "<+1030>-10:30<+11>-11,M10.1.0,M4.1.0",       39600, 37800 },    /* Australia/Lord_Howe: 30 min DST, own offset */
    { "SAST-2",                                     7200,  7200 },
    { "CST6CDT,M3.2.0,M11.1.0",                     -21600, -18000 },
    { "EET-2EEST,M3.5.0/3,M10.5.0/4",               7200,  10800 },    /* Europe/Athens */
    { "AST4ADT,M3.2.0/2:00:00,M11.1.0/2:00:00",     -14400, -10800 },
    { "<-02>2<-01>,M3.5.0,M10.5.0",                 -7200, -3600 },
    { "CET-1CEST,J90,J300",                         3600,  7200 },
    { "CET-1CEST,89,299/3",                         3600,  7200 },
};

static const char *bad[] = {
    "Europe/Paris",                 /* an IANA name: the library would give GMT */
    "Asia/Tokyo", "UTC", "Z", "",
    "CET-1CEST",                    /* DST name without rules: the library would assume the US rules */
    "CET-1CEST,M3.5.0",             /* one rule only */
    "CET-1CEST,M3.5.0,M10.5.0,",    /* trailing garbage the library would ignore */
    "CET-1 ",                       "CET -1", " CET-1", "CET-1\n",
    "CE-1", "ABCDEFG-1",            /* name too short / too long */
    "<+5>-5", "<CE>-1",             /* quoted name too short */
    "<+0530-5:30",                  /* no closing > */
    "CET", "CET-", "CET-x", "CET--1", "CET-25", "CET-1:60", "CET-1:00:60", "CET-1:", "CET-123",
    "CET-1CEST,M13.5.0,M10.5.0",    "CET-1CEST,M0.5.0,M10.5.0",
    "CET-1CEST,M3.6.0,M10.5.0",     "CET-1CEST,M3.0.0,M10.5.0",
    "CET-1CEST,M3.5.7,M10.5.0",     "CET-1CEST,M3.5,M10.5.0",
    "CET-1CEST,J0,J300",            "CET-1CEST,J366,J300", "CET-1CEST,366,300",
    "CET-1CEST,M3.5.0/25,M10.5.0",  "CET-1CEST,M3.5.0/-1,M10.5.0",     /* negative rule time: not accepted */
    "CET-1CEST,M3.5.0/,M10.5.0",
    "CET-1;rm -rf",  "CET-1\t", "\xc3\xa9t\xc3\xa9-1", "CET=1",
    "CET-1CEST,M3.5.0,M10.5.0/3 junk",
    "<CET>>-1",
};

static int utc_offset_at(const char *tz, time_t t)
{
    setenv("TZ", tz, 1);
    tzset();
    struct tm lt;
    localtime_r(&t, &lt);
    return (int)lt.tm_gmtoff;
}

int main(void)
{
    const time_t jan = 1736942400;   /* 2025-01-15 12:00:00 UTC */
    const time_t jul = 1752580800;   /* 2025-07-15 12:00:00 UTC */

    for (size_t i = 0; i < sizeof(good) / sizeof(good[0]); i++)
    {
        tz_posix_info_t info = {0};
        tz_check_t r = tz_posix_check(good[i].tz, &info);
        CHECK(r == TZ_OK, "'%s' refused: %s", good[i].tz, tz_check_str(r));
        int std_s = good[i].winter_s < good[i].summer_s ? good[i].winter_s : good[i].summer_s;   /* DST adds time */
        CHECK(info.utc_offset_s == std_s, "'%s' std offset %d, expected %d", good[i].tz, info.utc_offset_s, std_s);
        /* the host libc agrees with the table */
        CHECK(utc_offset_at(good[i].tz, jan) == good[i].winter_s, "'%s' host libc winter %d, table %d", good[i].tz,
                utc_offset_at(good[i].tz, jan), good[i].winter_s);
        CHECK(utc_offset_at(good[i].tz, jul) == good[i].summer_s, "'%s' host libc summer %d, table %d", good[i].tz,
                utc_offset_at(good[i].tz, jul), good[i].summer_s);
        CHECK(info.has_dst == (strchr(good[i].tz, ',') != NULL), "'%s' has_dst %d", good[i].tz, info.has_dst);
        CHECK(tz_posix_check(good[i].tz, NULL) == TZ_OK, "NULL info");
    }
    /* std offset of the table is east-positive: JST-9 is +9 h */
    { tz_posix_info_t i; tz_posix_check("JST-9", &i); CHECK(i.utc_offset_s == 32400, "JST-9 -> %d", i.utc_offset_s); }
    { tz_posix_info_t i; tz_posix_check("<-03>3", &i); CHECK(i.utc_offset_s == -10800, "<-03>3 -> %d", i.utc_offset_s); }

    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
        CHECK(tz_posix_check(bad[i], NULL) != TZ_OK, "'%s' accepted", bad[i]);

    /* what the host libc does with an IANA name has no portable answer; the reason for the checker is the picolibc
     * source (see timezone_posix.h): GMT, silently. */

    /* error classes */
    CHECK(tz_posix_check(NULL, NULL) == TZ_ERR_EMPTY, "NULL");
    CHECK(tz_posix_check("", NULL) == TZ_ERR_EMPTY, "empty");
    CHECK(tz_posix_check("CET-1\n", NULL) == TZ_ERR_CHARS, "control char");
    CHECK(tz_posix_check("Europe/Paris", NULL) == TZ_ERR_SYNTAX, "iana name");

    /* length bound: 63 accepted, 64 refused (the longest valid one we know is 38) */
    {
        char longest[80];
        /* "<+1030>-10:30<+11>-11," + two rules padded with a long rule time to reach 63 bytes */
        snprintf(longest, sizeof(longest), "<+1030>-10:30<+11>-11,M10.1.0/02:00:00,M4.1.0/02:00:00");
        CHECK(strlen(longest) <= TZ_POSIX_MAX_LEN && tz_posix_check(longest, NULL) == TZ_OK, "long valid (%zu)", strlen(longest));
        char s64[96];
        memset(s64, 'A', 64);
        s64[64] = '\0';
        CHECK(tz_posix_check(s64, NULL) == TZ_ERR_TOO_LONG, "64 bytes");
        memset(s64, 'A', 63);
        s64[63] = '\0';
        CHECK(tz_posix_check(s64, NULL) != TZ_ERR_TOO_LONG, "63 bytes not 'too long'");
        CHECK(tz_posix_check(s64, NULL) == TZ_ERR_SYNTAX, "63 letters are not a zone");
    }

    /* the default is valid and its label too */
    CHECK(tz_posix_check(TZ_DEFAULT_POSIX, NULL) == TZ_OK, "default posix");
    CHECK(tz_iana_check(TZ_DEFAULT_IANA), "default iana");
    CHECK(utc_offset_at(TZ_DEFAULT_POSIX, jul) == 7200, "default is Paris");

    /* labels */
    CHECK(tz_iana_check("Asia/Tokyo"), "Asia/Tokyo");
    CHECK(tz_iana_check("America/Argentina/Buenos_Aires"), "long label");
    CHECK(tz_iana_check("Etc/GMT+5"), "Etc/GMT+5");
    CHECK(!tz_iana_check(NULL), "NULL label");
    CHECK(!tz_iana_check(""), "empty label");
    CHECK(!tz_iana_check("/Paris"), "leading /");
    CHECK(!tz_iana_check("Europe/"), "trailing /");
    CHECK(!tz_iana_check("Europe//Paris"), "double /");
    CHECK(!tz_iana_check("Europe/Par is"), "space");
    CHECK(!tz_iana_check("Europe/Paris\n"), "newline");
    CHECK(!tz_iana_check("Europe/Par\xc3\xa9"), "non ASCII");
    {
        char s[64];
        memset(s, 'a', 40); s[40] = '\0';
        CHECK(tz_iana_check(s), "40 chars");
        memset(s, 'a', 41); s[41] = '\0';
        CHECK(!tz_iana_check(s), "41 chars");
    }

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
