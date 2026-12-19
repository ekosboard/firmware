/* Host test of time_format.c: the text of every minute of the day in both formats, midnight and noon, the compact form,
 * the range checks, the buffers, the characters that come out (the fonts of the firmware cover 0x20-0x7E and 0xA0-0xFF),
 * the format in force and the parsing of the API / NVS strings. */
#include "time_format.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define NBSP "\xC2\xA0"

static void hm(int h, int m, time_format_t f, const char *want)
{
    char out[TIME_FORMAT_BUF];
    bool ok = time_format_hm(out, sizeof(out), h, m, f);
    CHECK(ok && strcmp(out, want) == 0, "%02d:%02d %s: got \"%s\" want \"%s\"", h, m, time_format_str(f), out, want);
}

static void compact(int h, int m, time_format_t f, const char *want)
{
    char out[TIME_FORMAT_BUF];
    bool ok = time_format_hm_compact(out, sizeof(out), h, m, f);
    CHECK(ok && strcmp(out, want) == 0, "compact %02d:%02d %s: got \"%s\" want \"%s\"", h, m, time_format_str(f), out, want);
}

static void test_values(void)
{
    /* the four of the brief, both formats */
    hm(0, 0, TIME_FORMAT_24H, "00:00");
    hm(0, 0, TIME_FORMAT_12H, "12:00" NBSP "AM");
    hm(12, 0, TIME_FORMAT_24H, "12:00");
    hm(12, 0, TIME_FORMAT_12H, "12:00" NBSP "PM");
    hm(9, 5, TIME_FORMAT_24H, "09:05");
    hm(9, 5, TIME_FORMAT_12H, "9:05" NBSP "AM");
    hm(23, 59, TIME_FORMAT_24H, "23:59");
    hm(23, 59, TIME_FORMAT_12H, "11:59" NBSP "PM");
    /* around the turns */
    hm(0, 30, TIME_FORMAT_12H, "12:30" NBSP "AM");
    hm(11, 59, TIME_FORMAT_12H, "11:59" NBSP "AM");
    hm(12, 30, TIME_FORMAT_12H, "12:30" NBSP "PM");
    hm(13, 0, TIME_FORMAT_12H, "1:00" NBSP "PM");
    hm(1, 0, TIME_FORMAT_12H, "1:00" NBSP "AM");
    hm(14, 5, TIME_FORMAT_24H, "14:05");
    hm(14, 5, TIME_FORMAT_12H, "2:05" NBSP "PM");
    hm(0, 30, TIME_FORMAT_24H, "00:30");
}

static void test_compact(void)
{
    compact(0, 0, TIME_FORMAT_12H, "12:00a");
    compact(12, 0, TIME_FORMAT_12H, "12:00p");
    compact(9, 5, TIME_FORMAT_12H, "9:05a");
    compact(23, 59, TIME_FORMAT_12H, "11:59p");
    compact(9, 5, TIME_FORMAT_24H, "09:05");       /* 24h has no compact form: the same text */
}

static void test_parts(void)
{
    char d[8], s[4];
    CHECK(time_format_hm_parts(d, sizeof(d), s, sizeof(s), 0, 0, TIME_FORMAT_12H) && !strcmp(d, "12:00") && !strcmp(s, "AM"), "parts midnight");
    CHECK(time_format_hm_parts(d, sizeof(d), s, sizeof(s), 12, 0, TIME_FORMAT_12H) && !strcmp(d, "12:00") && !strcmp(s, "PM"), "parts noon");
    CHECK(time_format_hm_parts(d, sizeof(d), s, sizeof(s), 9, 5, TIME_FORMAT_12H) && !strcmp(d, "9:05") && !strcmp(s, "AM"), "parts 9:05");
    CHECK(time_format_hm_parts(d, sizeof(d), s, sizeof(s), 23, 59, TIME_FORMAT_24H) && !strcmp(d, "23:59") && s[0] == '\0', "parts 24h has no suffix");
    CHECK(time_format_hm_parts(NULL, 0, NULL, 0, 9, 5, TIME_FORMAT_12H), "NULL buffers are fine");
    CHECK(time_format_hm_parts(NULL, 0, s, sizeof(s), 9, 5, TIME_FORMAT_12H) && !strcmp(s, "AM"), "digits NULL");
}

/* every minute of the day, against a formula written the other way round */
static void test_every_minute(void)
{
    for (int f = 0; f < 2; f++)
        for (int h = 0; h < 24; h++)
            for (int m = 0; m < 60; m++)
            {
                char want[48], got[TIME_FORMAT_BUF];
                if (f == 0)
                    snprintf(want, sizeof(want), "%02d:%02d", h, m);
                else
                {
                    int hh = (h == 0) ? 12 : (h > 12 ? h - 12 : h);
                    snprintf(want, sizeof(want), "%d:%02d" NBSP "%s", hh, m, h < 12 ? "AM" : "PM");
                }
                bool ok = time_format_hm(got, sizeof(got), h, m, (time_format_t)f);
                CHECK(ok && strcmp(got, want) == 0, "%d:%d f%d got \"%s\" want \"%s\"", h, m, f, got, want);
                /* only the characters the fonts have: 0x20-0x7E, and the no-break space as C2 A0 */
                for (const unsigned char *p = (const unsigned char *)got; *p; p++)
                {
                    if (*p == 0xC2 && p[1] == 0xA0) { p++; continue; }
                    CHECK(*p >= 0x20 && *p <= 0x7E, "%d:%d f%d byte 0x%02X out of the fonts", h, m, f, *p);
                }
                CHECK(strlen(got) < TIME_FORMAT_BUF, "fits TIME_FORMAT_BUF");
            }
}

static void test_range(void)
{
    static const int bad[][2] = { {-1, 0}, {24, 0}, {0, -1}, {0, 60}, {99, 99}, {-5, 70}, {2147483647, 0}, {0, -2147483647 - 1} };
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
        for (int f = 0; f < 2; f++)
        {
            char out[TIME_FORMAT_BUF] = "xxxx", d[8] = "xx", s[4] = "xx", c[TIME_FORMAT_BUF] = "xx";
            CHECK(!time_format_hm(out, sizeof(out), bad[i][0], bad[i][1], (time_format_t)f) && out[0] == '\0', "out of range %d:%d", bad[i][0], bad[i][1]);
            CHECK(!time_format_hm_parts(d, sizeof(d), s, sizeof(s), bad[i][0], bad[i][1], (time_format_t)f) && !d[0] && !s[0], "parts out of range");
            CHECK(!time_format_hm_compact(c, sizeof(c), bad[i][0], bad[i][1], (time_format_t)f) && !c[0], "compact out of range");
        }
}

static void test_buffers(void)
{
    /* a short buffer is cut and still ends with a NUL; a size of 0 writes nothing; a canary after the buffer stays */
    for (size_t n = 1; n <= 12; n++)
    {
        char raw[16];
        memset(raw, 0x7F, sizeof(raw));
        time_format_hm(raw, n, 12, 0, TIME_FORMAT_12H);
        CHECK(memchr(raw, '\0', n) != NULL, "n=%zu ends with a NUL", n);
        CHECK(raw[n] == 0x7F, "n=%zu wrote past the buffer", n);
    }
    char c = 0x55;
    time_format_hm(&c, 0, 12, 0, TIME_FORMAT_12H);
    CHECK(c == 0x55, "size 0 writes nothing");
    time_format_hm(NULL, 0, 12, 0, TIME_FORMAT_12H);
    time_format_hm(NULL, 5, 12, 0, TIME_FORMAT_12H);
    time_format_hm_compact(NULL, 0, 12, 0, TIME_FORMAT_12H);
}

static void test_current(void)
{
    CHECK(time_format_current() == TIME_FORMAT_24H, "default is 24h");
    time_format_set_current(TIME_FORMAT_12H);
    CHECK(time_format_current() == TIME_FORMAT_12H, "set 12h");
    time_format_set_current((time_format_t)7);      /* not a value: 24h, never a third state */
    CHECK(time_format_current() == TIME_FORMAT_24H, "garbage reads as 24h");
    time_format_set_current(TIME_FORMAT_24H);
}

static void test_parse(void)
{
    time_format_t f = TIME_FORMAT_12H;
    CHECK(time_format_parse("24h", &f) && f == TIME_FORMAT_24H, "24h");
    CHECK(time_format_parse("12h", &f) && f == TIME_FORMAT_12H, "12h");
    CHECK(time_format_parse("12h", NULL), "NULL out is allowed");
    static const char *const bad[] = { NULL, "", "12H", "24H", "12", "24", "12h ", " 12h", "12hr", "am", "true", "0", "1", "12h\n" };
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
    {
        f = TIME_FORMAT_12H;
        CHECK(!time_format_parse(bad[i], &f) && f == TIME_FORMAT_12H, "refused: %s", bad[i] ? bad[i] : "(null)");
        CHECK(time_format_from_stored(bad[i]) == TIME_FORMAT_24H, "stored garbage reads as 24h: %s", bad[i] ? bad[i] : "(null)");
    }
    CHECK(time_format_from_stored("12h") == TIME_FORMAT_12H, "stored 12h");
    CHECK(!strcmp(time_format_str(TIME_FORMAT_12H), "12h") && !strcmp(time_format_str(TIME_FORMAT_24H), "24h"), "strings");
    CHECK(!strcmp(time_format_str((time_format_t)9), "24h"), "str of garbage");
}

int main(void)
{
    test_values();
    test_compact();
    test_parts();
    test_every_minute();
    test_range();
    test_buffers();
    test_current();
    test_parse();
    printf("time_format: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
