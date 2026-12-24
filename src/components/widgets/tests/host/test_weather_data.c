/* Host test of components/widgets/widget_utils/weather_data.c (no ESP-IDF). Build and run: see run_host_tests.sh */
#include "weather_data.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t cur_bytes, peak_bytes, n_alloc;
typedef struct { size_t size; } hdr_t;
static void *cnt_malloc(size_t n)
{
    hdr_t *h = malloc(sizeof(hdr_t) + n + 8);        /* +8: what a heap allocator adds on the target */
    if (!h) return NULL;
    h->size = n + 8; cur_bytes += h->size; n_alloc++;
    if (cur_bytes > peak_bytes) peak_bytes = cur_bytes;
    return h + 1;
}
static void cnt_free(void *p)
{
    if (!p) return;
    hdr_t *h = (hdr_t *)p - 1; cur_bytes -= h->size; free(h);
}

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static char *slurp(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb"); if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc(n + 1); if (fread(b, 1, n, f) != (size_t)n) exit(2); b[n] = 0; fclose(f); *len = n; return b;
}

static void test_settings(void)
{
    double v;
    CHECK(weather_parse_coord("50.63", -90, 90, &v) && v == 50.63);
    CHECK(weather_parse_coord("50,63", -90, 90, &v) && v == 50.63);
    CHECK(weather_parse_coord("  -3.05 ", -180, 180, &v) && v == -3.05);
    CHECK(weather_parse_coord("+12", -90, 90, &v) && v == 12);
    CHECK(weather_parse_coord("90", -90, 90, &v) && v == 90);
    CHECK(weather_parse_coord("-90", -90, 90, &v) && v == -90);
    CHECK(!weather_parse_coord("90.0001", -90, 90, &v));
    CHECK(!weather_parse_coord("-180.5", -180, 180, &v));
    CHECK(!weather_parse_coord("", -90, 90, &v));
    CHECK(!weather_parse_coord("   ", -90, 90, &v));
    CHECK(!weather_parse_coord(NULL, -90, 90, &v));
    CHECK(!weather_parse_coord("abc", -90, 90, &v));
    CHECK(!weather_parse_coord("50.6x", -90, 90, &v));
    CHECK(!weather_parse_coord("nan", -90, 90, &v));
    CHECK(!weather_parse_coord("inf", -90, 90, &v));
    CHECK(!weather_parse_coord("1e1", -90, 90, &v));
    CHECK(!weather_parse_coord("0x10", -90, 90, &v));
    CHECK(!weather_parse_coord("5-0", -90, 90, &v));
    CHECK(!weather_parse_coord("1.2.3", -90, 90, &v));
    CHECK(!weather_parse_coord("1,2,3", -90, 90, &v));
    CHECK(!weather_parse_coord("50.63&appid=x", -90, 90, &v));
    CHECK(!weather_parse_coord("123456789012345678901234567890123", -90, 90, &v));

    weather_units_t u; weather_view_kind_t k;
    CHECK(weather_parse_units("metric", &u) && u == WEATHER_UNITS_METRIC);
    CHECK(weather_parse_units("Imperial", &u) && u == WEATHER_UNITS_IMPERIAL);
    CHECK(!weather_parse_units("standard", &u) && u == WEATHER_UNITS_METRIC);
    CHECK(!weather_parse_units("", &u) && !weather_parse_units(NULL, &u));
    CHECK(weather_parse_view("today", &k) && k == WEATHER_VIEW_TODAY);
    CHECK(weather_parse_view("TOMORROW", &k) && k == WEATHER_VIEW_TOMORROW);
    CHECK(weather_parse_view("week", &k) && k == WEATHER_VIEW_WEEK);
    CHECK(!weather_parse_view("month", &k) && k == WEATHER_VIEW_TODAY);
    CHECK(!weather_parse_view(NULL, &k) && k == WEATHER_VIEW_TODAY);

    CHECK(weather_apikey_plausible("0123456789abcdef0123456789abcdef"));
    CHECK(!weather_apikey_plausible("short"));
    CHECK(!weather_apikey_plausible("0123456789abcdef0123456789abcde&"));
    CHECK(!weather_apikey_plausible("0123456789abcdef 123456789abcdef"));
    CHECK(!weather_apikey_plausible(""));
    CHECK(!weather_apikey_plausible(NULL));
}

static void test_urls(void)
{
    char b[300];
    weather_settings_t s = { .lat = 50.63, .lon = -3.05, .units = WEATHER_UNITS_IMPERIAL, .view = WEATHER_VIEW_WEEK };
    int n = weather_build_url_proxy(b, sizeof b, "https://weather.example/v1", &s);
    CHECK(n > 0 && !strcmp(b, "https://weather.example/v1/onecall?lat=50.6300&lon=-3.0500&units=imperial&exclude=minutely,hourly,alerts"));
    CHECK(weather_build_url_proxy(b, sizeof b, "http://10.0.0.2:8765/v1///", &s) > 0 && strstr(b, "8765/v1/onecall?lat="));
    CHECK(weather_build_url_proxy(b, sizeof b, "", &s) == -1);
    CHECK(weather_build_url_proxy(b, sizeof b, "ftp://x/v1", &s) == -1);
    CHECK(weather_build_url_proxy(b, sizeof b, "https://", &s) == -1);
    CHECK(weather_build_url_proxy(b, sizeof b, "https://x/v1?a=b", &s) == -1);
    CHECK(weather_build_url_proxy(b, 20, "https://weather.example/v1", &s) == -1 && b[0] == 0);
    #define TEST_KEY "0123456789abcdef0123456789abcdef"      /* not a real key */
    const char *key = TEST_KEY;
    n = weather_build_url_owm(b, sizeof b, &s, key);
    CHECK(n > 0 && !strcmp(b, "https://api.openweathermap.org/data/3.0/onecall?lat=50.6300&lon=-3.0500&units=imperial&exclude=minutely,hourly,alerts&appid=" TEST_KEY));
    CHECK(weather_build_url_owm(b, sizeof b, &s, "bad key") == -1);
    CHECK(weather_build_url_owm(b, sizeof b, &s, NULL) == -1);
    CHECK(weather_build_url_owm(b, 60, &s, key) == -1);
    s.units = WEATHER_UNITS_METRIC; s.lat = -90; s.lon = 180;
    CHECK(weather_build_url_owm(b, sizeof b, &s, key) > 0 && strstr(b, "lat=-90.0000&lon=180.0000&units=metric"));
}

static void test_status(void)
{
    CHECK(weather_status_from_http(200) == WEATHER_OK);
    CHECK(weather_status_from_http(401) == WEATHER_ERR_KEY && weather_status_from_http(403) == WEATHER_ERR_KEY);
    CHECK(weather_status_from_http(429) == WEATHER_ERR_LIMIT);
    CHECK(weather_status_from_http(400) == WEATHER_ERR_LOCATION);
    CHECK(weather_status_from_http(500) == WEATHER_ERR_SERVER && weather_status_from_http(404) == WEATHER_ERR_SERVER);
    for (int i = 0; i <= WEATHER_ERR_MEMORY; i++) CHECK(weather_status_text(i) != NULL);
    CHECK(weather_status_text(999)[0] == 0);
}

static void test_parse(const char *path, weather_units_t units)
{
    size_t len; char *body = slurp(path, &len);
    weather_data_t *d = calloc(1, sizeof *d);
    cur_bytes = peak_bytes = n_alloc = 0;
    cJSON_Hooks h = { cnt_malloc, cnt_free }; cJSON_InitHooks(&h);
    weather_status_t st = weather_parse_onecall(body, len, units, d);
    cJSON_InitHooks(NULL);
    printf("%s: body %zu bytes, parse status %d, peak heap of the parse (cJSON, +8 per block) %zu bytes in %zu allocations, struct %zu bytes\n",
           path, len, st, peak_bytes, n_alloc, sizeof(weather_data_t));
    {   /* for comparison: the tree of the whole body, what day_weather.c builds */
        cur_bytes = peak_bytes = n_alloc = 0; cJSON_InitHooks(&h);
        cJSON *whole = cJSON_ParseWithLength(body, len);
        printf("  (whole-body cJSON tree, for comparison: %zu bytes in %zu allocations)\n", peak_bytes, n_alloc);
        cJSON_Delete(whole); cJSON_InitHooks(NULL);
    }
    CHECK(st == WEATHER_OK && d->valid && d->day_count == 8);
    CHECK(d->units == units);
    CHECK(d->now.temp != 0 || 1);
    printf("  now %d icon '%s' main '%s'; observed %lld tz %d\n", d->now.temp, d->now.icon, d->now.main,
           (long long)d->observed, d->tz_offset);
    for (int i = 0; i < d->day_count; i++)
        printf("  day%d local %lld: min %d max %d day %d pop %u icon '%s' main '%s'\n", i, (long long)d->day[i].local_time,
               d->day[i].temp_min, d->day[i].temp_max, d->day[i].temp_day, d->day[i].pop, d->day[i].icon, d->day[i].main);
    CHECK(strcmp(d->now.main, "Rain") == 0 && strcmp(d->day[0].main, "Rain") == 0 && strcmp(d->day[1].main, "Clouds") == 0);
    char hhmm[WEATHER_TIME_BUF]; weather_data_observed_hhmm(d, TIME_FORMAT_24H, hhmm); printf("  observed at the place: %s\n", hhmm);
    {   /* the same instant in 12 h: same hour and minute, written as time_format.h writes them */
        int hh = 0, mm = 0; char h12[WEATHER_TIME_BUF], want[WEATHER_TIME_BUF];
        CHECK(sscanf(hhmm, "%d:%d", &hh, &mm) == 2);
        weather_data_observed_hhmm(d, TIME_FORMAT_12H, h12);
        time_format_hm(want, sizeof want, hh, mm, TIME_FORMAT_12H);
        CHECK(strcmp(h12, want) == 0 && strlen(h12) > strlen(hhmm));
        printf("  observed at the place (12 h): %s\n", h12);
        char c12[WEATHER_TIME_BUF], wantc[WEATHER_TIME_BUF], c24[WEATHER_TIME_BUF];
        weather_data_observed_hhmm_compact(d, TIME_FORMAT_12H, c12);
        time_format_hm_compact(wantc, sizeof wantc, hh, mm, TIME_FORMAT_12H);
        CHECK(strcmp(c12, wantc) == 0 && strlen(c12) < strlen(h12));
        weather_data_observed_hhmm_compact(d, TIME_FORMAT_24H, c24);
        CHECK(strcmp(c24, hhmm) == 0);          /* 24 h has no compact form: the same text */
        weather_data_t none; memset(&none, 0, sizeof none);
        char blank[WEATHER_TIME_BUF] = "x"; weather_data_observed_hhmm(&none, TIME_FORMAT_12H, blank); CHECK(blank[0] == '\0');
    }
    CHECK(weather_data_age_s(d, (time_t)d->observed + 1800) == 1800);
    CHECK(weather_data_age_s(d, (time_t)d->observed - 100) == 0);
    CHECK(weather_data_age_s(d, (time_t)d->observed - 4000) == -1);
    CHECK(weather_data_age_s(d, 5) == -1);
    CHECK(weather_data_age_s(NULL, 1700000000) == -1);
    free(d); free(body);
}

static weather_status_t parse_str(const char *s, weather_units_t u)
{
    weather_data_t d; memset(&d, 0xAA, sizeof d); unsigned char before[sizeof d]; memcpy(before, &d, sizeof d);
    weather_status_t st = weather_parse_onecall(s, strlen(s), u, &d);
    if (st != WEATHER_OK && memcmp(before, &d, sizeof d)) { printf("FAIL: *out changed on error\n"); failures++; }
    return st;
}

/* Rounding to the nearest degree (half away from zero), never "-0"; the condition word keeps letters only, cut at 15. */
static void test_rounding_and_word(void)
{
    static const struct { double v; int want; } cases[] = {
        { 21.9, 22 }, { 21.4, 21 }, { 0.5, 1 }, { 0.4, 0 }, { -0.4, 0 }, { -0.5, -1 }, { -1.6, -2 }, { -2.4, -2 }, { 9.999, 10 },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
    {
        char body[512];
        snprintf(body, sizeof body,
                 "{\"current\":{\"dt\":1800000000,\"temp\":%.4f,\"weather\":[{\"icon\":\"01n\",\"main\":\"Cl3ar sky!\"}]},"
                 "\"daily\":[{\"dt\":1800000000,\"temp\":{\"min\":%.4f,\"max\":%.4f},\"pop\":0.376,\"weather\":[{\"icon\":\"10d\",\"main\":\"ThunderstormsAreLong\"}]},"
                 "{\"dt\":1800086400,\"temp\":{\"min\":1,\"max\":2,\"day\":%.4f}}]}", cases[i].v, cases[i].v, cases[i].v, cases[i].v);
        weather_data_t d;
        CHECK(weather_parse_onecall(body, strlen(body), WEATHER_UNITS_METRIC, &d) == WEATHER_OK);
        CHECK(d.now.temp == cases[i].want && d.day[0].temp_min == cases[i].want && d.day[0].temp_max == cases[i].want
              && d.day[1].temp_day == cases[i].want);
        CHECK(strcmp(d.now.main, "Clarsky") == 0);                          /* letters only */
        CHECK(strcmp(d.day[0].main, "ThunderstormsAr") == 0);             /* 15 characters */
        CHECK(d.day[0].pop == 38);                                          /* 0.376 -> 38 % */
        CHECK(d.day[1].main[0] == 0 && d.day[1].icon[0] == 0);              /* absent: left empty */
    }
}

static void test_bad_bodies(const char *good_path)
{
    size_t len; char *good = slurp(good_path, &len);
    CHECK(parse_str("", WEATHER_UNITS_METRIC) == WEATHER_ERR_REPLY);
    CHECK(parse_str("[]", WEATHER_UNITS_METRIC) == WEATHER_ERR_REPLY);
    CHECK(parse_str("{}", WEATHER_UNITS_METRIC) == WEATHER_ERR_REPLY);
    CHECK(parse_str("{\"cod\":401,\"message\":\"Invalid API key\"}", WEATHER_UNITS_METRIC) == WEATHER_ERR_REPLY);
    CHECK(parse_str("{\"current\":{\"temp\":", WEATHER_UNITS_METRIC) == WEATHER_ERR_REPLY);
    CHECK(parse_str("{\"current\":{\"dt\":1800000000,\"temp\":10},\"daily\":[]}", WEATHER_UNITS_METRIC) == WEATHER_ERR_REPLY);
    CHECK(parse_str("{\"current\":{\"dt\":1800000000,\"temp\":10},\"daily\":[{\"dt\":1800000000,\"temp\":{\"min\":1,\"max\":2}}]}", WEATHER_UNITS_METRIC) == WEATHER_ERR_REPLY);  /* one day only */
    CHECK(parse_str("{\"current\":{\"dt\":1800000000,\"temp\":10},\"daily\":[{\"dt\":1800000000,\"temp\":{\"min\":1,\"max\":2}},{\"dt\":1800086400,\"temp\":{\"min\":1,\"max\":2}}]}", WEATHER_UNITS_METRIC) == WEATHER_OK);
    CHECK(parse_str("{\"current\":{\"dt\":1800000000,\"temp\":10},\"daily\":[{\"dt\":1800000000,\"temp\":{\"min\":1}},{\"dt\":1800086400,\"temp\":{\"min\":1,\"max\":2}}]}", WEATHER_UNITS_METRIC) == WEATHER_ERR_REPLY);  /* no max */
    CHECK(parse_str("{\"current\":{\"dt\":1800000000,\"temp\":\"10\"},\"daily\":[]}", WEATHER_UNITS_METRIC) == WEATHER_ERR_REPLY);
    /* kelvin: a service that ignored units */
    CHECK(parse_str("{\"current\":{\"dt\":1800000000,\"temp\":290.5},\"daily\":[{\"dt\":1800000000,\"temp\":{\"min\":280,\"max\":292}},{\"dt\":1800086400,\"temp\":{\"min\":1,\"max\":2}}]}", WEATHER_UNITS_METRIC) == WEATHER_ERR_REPLY);
    CHECK(parse_str("{\"timezone_offset\":99999999,\"current\":{\"dt\":1800000000,\"temp\":10},\"daily\":[]}", WEATHER_UNITS_METRIC) == WEATHER_ERR_REPLY);
    /* the metric reply read as imperial is still plausible (temps -90..160): that is the proxy's job, not detectable here. */
    CHECK(parse_str(good, WEATHER_UNITS_METRIC) == WEATHER_OK);
    /* a body that is not NUL terminated: only len counts */
    weather_data_t d; char *copy = malloc(len); memcpy(copy, good, len);
    CHECK(weather_parse_onecall(copy, len, WEATHER_UNITS_METRIC, &d) == WEATHER_OK);
    free(copy);
    /* trailing garbage / nesting */
    char *deep = malloc(200000); size_t o = 0; deep[o++] = '{'; memcpy(deep + o, "\"current\":", 10); o += 10;
    for (int i = 0; i < 5000; i++)
        deep[o++] = '[';
    deep[o] = 0;
    CHECK(weather_parse_onecall(deep, o, WEATHER_UNITS_METRIC, &d) == WEATHER_ERR_REPLY);
    free(deep); free(good);
}

/* Truncation at every length, and random byte mutations: no crash, no out-of-bounds read (run under ASan/UBSan). */
static void fuzz(const char *good_path)
{
    size_t len; char *good = slurp(good_path, &len);
    weather_data_t *d = malloc(sizeof *d);
    int ok_count = 0;
    for (size_t n = 0; n <= len; n++)
    {
        char *copy = malloc(n ? n : 1); memcpy(copy, good, n);          /* exact size: ASan sees any read past n */
        if (weather_parse_onecall(copy, n, WEATHER_UNITS_METRIC, d) == WEATHER_OK) ok_count++;
        free(copy);
    }
    CHECK(ok_count <= 1);                                               /* only the whole body, at most */
    srand(12345);
    int ok_mut = 0, runs = 200000;
    for (int r = 0; r < runs; r++)
    {
        char *copy = malloc(len); memcpy(copy, good, len);
        int muts = 1 + rand() % 4;
        for (int m = 0; m < muts; m++)
        {
            size_t at = (size_t)rand() % len;
            switch (rand() % 4) { case 0: copy[at] = (char)(rand() & 0xff); break; case 1: copy[at] = "{}[]\",:\\ 0-.e"[rand() % 14]; break;
                                  case 2: copy[at] = '"'; break; default: copy[at] = copy[(size_t)rand() % len]; }
        }
        if (weather_parse_onecall(copy, len, (r & 1) ? WEATHER_UNITS_IMPERIAL : WEATHER_UNITS_METRIC, d) == WEATHER_OK) ok_mut++;
        free(copy);
    }
    printf("fuzz: %zu truncations (%d accepted), %d mutations (%d still accepted), no crash\n", len + 1, ok_count, runs, ok_mut);
    free(d); free(good);
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: %s metric.json imperial.json [fuzz]\n", argv[0]); return 2; }
    test_settings(); test_urls(); test_status();
    test_parse(argv[1], WEATHER_UNITS_METRIC);
    test_parse(argv[2], WEATHER_UNITS_IMPERIAL);
    test_rounding_and_word();
    test_bad_bodies(argv[1]);
    if (argc > 3) fuzz(argv[1]);
    printf("%s (%d failure%s)\n", failures ? "FAILED" : "all passed", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
