/* Host test of json_value_logic.c (settings and plan, values, states, layout). Built by run-json.sh. */
#include "json_value_logic.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failed;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ------------------------------------------------------------------ a settings table */

typedef struct { const char *key; const char *value; } kv_t;

static const char *table_get(void *ctx, const char *key)
{
    for (const kv_t *p = ctx; p->key; p++)
        if (strcmp(p->key, key) == 0)
            return p->value;
    return NULL;
}

static void build(jv_plan_t *plan, const kv_t *kv)
{
    jv_plan_build(plan, table_get, (void *)kv);
}

static void test_plan(void)
{
    jv_plan_t p;

    /* a fresh widget: nothing set */
    build(&p, (kv_t[]){ { NULL, NULL } });
    CHECK(p.active == 1 && p.line[0].active && !p.line[1].active);
    CHECK(p.line[0].state == JV_NO_ADDRESS && p.url_count == 0 && jv_plan_no_address(&p));
    CHECK(p.decimals == -1 && !p.decimals_bad && !p.auth_bad && p.authorization[0] == '\0');

    /* the defaults of the template: every key there, all empty */
    build(&p, (kv_t[]){ { "label_1", "" }, { "url_1", "" }, { "path_1", "" }, { "unit_1", "" }, { "label_2", "" }, { "decimals", "" },
        { "authorization", "" }, { NULL, NULL } });
    CHECK(p.active == 1 && jv_plan_no_address(&p) && !p.decimals_bad);

    /* one line */
    build(&p, (kv_t[]){ { "label_1", "Living room" }, { "url_1", "http://192.168.1.20:8123/api/states/sensor.t" },
        { "path_1", "state" }, { "unit_1", "°C" }, { NULL, NULL } });
    CHECK(p.active == 1 && p.url_count == 1 && p.line[0].state == JV_OK && p.line[0].url_index == 0);
    CHECK(strcmp(p.line[0].label, "Living room") == 0 && strcmp(p.line[0].unit, "°C") == 0 && strcmp(p.line[0].path, "state") == 0);
    CHECK(p.line[0].steps.count == 1 && !jv_plan_no_address(&p));

    /* a path set without an address: No address, and the widget says it as a whole */
    build(&p, (kv_t[]){ { "path_1", "state" }, { NULL, NULL } });
    CHECK(p.line[0].state == JV_NO_ADDRESS && jv_plan_no_address(&p));

    /* the address of a line is reused by the next ones; the same address twice is one request */
    build(&p, (kv_t[]){
        { "url_1", "https://a.example/x.json" }, { "path_1", "t" },
        { "path_2", "h" },                                                           /* reuses line 1 */
        { "url_3", "https://b.example/y.json" }, { "path_3", "p" },
        { "url_4", "https://a.example/x.json" }, { "path_4", "w" },                  /* the first address again */
        { NULL, NULL } });
    CHECK(p.active == 4 && p.url_count == 2);
    CHECK(p.line[0].url_index == 0 && p.line[1].url_index == 0 && p.line[2].url_index == 1 && p.line[3].url_index == 0);
    CHECK(strcmp(p.url[0], "https://a.example/x.json") == 0 && strcmp(p.url[1], "https://b.example/y.json") == 0);
    CHECK(p.line[1].state == JV_OK && p.line[3].state == JV_OK);

    /* line 3 reuses line 2's own address, not line 1's */
    build(&p, (kv_t[]){ { "url_1", "http://a/1" }, { "path_1", "x" }, { "url_2", "http://b/2" }, { "path_2", "y" }, { "path_3", "z" }, { NULL, NULL } });
    CHECK(p.url_count == 2 && p.line[2].url_index == 1 && p.active == 3 && !p.line[3].active);

    /* a gap: line 2 empty, line 3 set */
    build(&p, (kv_t[]){ { "url_1", "http://a/1" }, { "path_1", "x" }, { "path_3", "z" }, { NULL, NULL } });
    CHECK(p.active == 2 && !p.line[1].active && p.line[2].active && p.line[2].url_index == 0 && p.line[2].state == JV_OK);

    /* a bad address is bad for the lines that reuse it; a good one after it is good again */
    build(&p, (kv_t[]){ { "url_1", "ftp://x/y" }, { "path_1", "a" }, { "path_2", "b" }, { "url_3", "http://ok/z" }, { "path_3", "c" }, { NULL, NULL } });
    CHECK(p.line[0].state == JV_BAD_ADDRESS && p.line[1].state == JV_BAD_ADDRESS && p.line[2].state == JV_OK && p.url_count == 1);
    CHECK(!jv_plan_no_address(&p));
    build(&p, (kv_t[]){ { "url_1", "http://a b/c" }, { "path_1", "a" }, { NULL, NULL } });
    CHECK(p.line[0].state == JV_BAD_ADDRESS && p.url_count == 0);
    build(&p, (kv_t[]){ { "url_1", "homeassistant.local:8123/api" }, { "path_1", "a" }, { NULL, NULL } });
    CHECK(p.line[0].state == JV_BAD_ADDRESS);
    build(&p, (kv_t[]){ { "url_1", "  http://ok/z \n" }, { "path_1", " a.b " }, { NULL, NULL } });
    CHECK(p.line[0].state == JV_OK && strcmp(p.url[0], "http://ok/z") == 0 && strcmp(p.line[0].path, "a.b") == 0);
    {
        char longurl[400];
        strcpy(longurl, "http://x/");
        memset(longurl + 9, 'a', 300);
        longurl[309] = '\0';
        build(&p, (kv_t[]){ { "url_1", longurl }, { "path_1", "a" }, { NULL, NULL } });
        CHECK(p.line[0].state == JV_BAD_ADDRESS && p.url_count == 0);
    }

    /* a bad path is the line's problem only */
    build(&p, (kv_t[]){ { "url_1", "http://a/1" }, { "path_1", "a..b" }, { "path_2", "ok" }, { NULL, NULL } });
    CHECK(p.line[0].state == JV_BAD_PATH && p.line[1].state == JV_OK);
    {
        char longpath[200];
        memset(longpath, 'p', sizeof longpath);
        longpath[199] = '\0';
        build(&p, (kv_t[]){ { "url_1", "http://a/1" }, { "path_1", longpath }, { NULL, NULL } });
        CHECK(p.line[0].state == JV_BAD_PATH);
    }
    build(&p, (kv_t[]){ { "url_1", "http://a/1" }, { "path_1", "$.a[0]" }, { NULL, NULL } });
    CHECK(p.line[0].state == JV_OK && p.line[0].steps.count == 2);

    /* labels and units are cut on a character, controls become blanks */
    build(&p, (kv_t[]){ { "url_1", "http://a/1" }, { "label_1", "Température extérieure du jardin" }, { "unit_1", "€€€€€€€€€€" },
        { "label_2", "a\tb\nc" }, { NULL, NULL } });
    CHECK(strlen(p.line[0].label) <= JV_LABEL_MAX && (strlen(p.line[0].label) == JV_LABEL_MAX || strlen(p.line[0].label) == JV_LABEL_MAX - 1));
    CHECK(strlen(p.line[0].unit) == 6);                       /* 8 bytes fit two euro signs (3 bytes each) at most: 6 */
    CHECK(strcmp(p.line[1].label, "a b c") == 0);

    /* decimals */
    const char *dec[] = { "0", "1", "2", "6" };
    for (int i = 0; i < 4; i++)
    {
        build(&p, (kv_t[]){ { "decimals", dec[i] }, { NULL, NULL } });
        CHECK(!p.decimals_bad && p.decimals == atoi(dec[i]));
    }
    build(&p, (kv_t[]){ { "decimals", " 3 " }, { NULL, NULL } });
    CHECK(p.decimals == 3 && !p.decimals_bad);
    const char *baddec[] = { "7", "-1", "x", "1.5", "10", "auto" };
    for (int i = 0; i < 6; i++)
    {
        build(&p, (kv_t[]){ { "decimals", baddec[i] }, { NULL, NULL } });
        CHECK(p.decimals_bad && p.decimals == -1);
    }

    /* authorization */
    build(&p, (kv_t[]){ { "authorization", "  Bearer abc.def.ghi " }, { "url_1", "http://a/1" }, { NULL, NULL } });
    CHECK(strcmp(p.authorization, "Bearer abc.def.ghi") == 0 && !p.auth_bad && p.line[0].state == JV_OK);
    build(&p, (kv_t[]){ { "authorization", "Bearer x\r\nX-Evil: 1" }, { "url_1", "http://a/1" }, { NULL, NULL } });
    CHECK(p.auth_bad && p.authorization[0] == '\0' && p.line[0].state == JV_BAD_AUTH);
    {
        char longauth[JV_AUTH_MAX + 50];
        memset(longauth, 'A', sizeof longauth);
        longauth[sizeof longauth - 1] = '\0';
        build(&p, (kv_t[]){ { "authorization", longauth }, { "url_1", "http://a/1" }, { NULL, NULL } });
        CHECK(p.auth_bad && p.line[0].state == JV_BAD_AUTH);
        memset(longauth, 'A', JV_AUTH_MAX);
        longauth[JV_AUTH_MAX] = '\0';
        build(&p, (kv_t[]){ { "authorization", longauth }, { "url_1", "http://a/1" }, { NULL, NULL } });
        CHECK(!p.auth_bad && strlen(p.authorization) == JV_AUTH_MAX);
    }

    /* the secrets are wiped */
    build(&p, (kv_t[]){ { "authorization", "Bearer secret" }, { "url_1", "http://a/token=secret" }, { NULL, NULL } });
    jv_plan_wipe(&p);
    const unsigned char *b = (const unsigned char *)&p;
    bool zero = true;
    for (size_t i = 0; i < sizeof p; i++)
        if (b[i])
            zero = false;
    CHECK(zero);
}

/* ------------------------------------------------------------------ values */

static jv_state_t fmt_doc(const char *doc, const char *path, int decimals, char *out)
{
    jv_line_t line;
    memset(&line, 0, sizeof line);
    snprintf(line.path, sizeof line.path, "%s", path);
    if (!jp_path_parse(line.path, &line.steps))
        return JV_BAD_PATH;
    return jv_read(doc, strlen(doc), &line, decimals, out, JV_TEXT_MAX);
}

static bool shows(const char *doc, const char *path, int decimals, const char *want)
{
    char out[JV_TEXT_MAX];
    const jv_state_t st = fmt_doc(doc, path, decimals, out);
    if (st != JV_OK || strcmp(out, want) != 0)
    {
        printf("FAIL shows %s %s decimals %d: state %d \"%s\", wanted \"%s\"\n", doc, path, decimals, (int)st, out, want);
        return false;
    }
    return true;
}

static bool says(const char *doc, const char *path, int decimals, jv_state_t want)
{
    char out[JV_TEXT_MAX];
    const jv_state_t st = fmt_doc(doc, path, decimals, out);
    if (st != want || out[0] != '\0')
    {
        printf("FAIL says %s %s decimals %d: state %d \"%s\", wanted %d\n", doc, path, decimals, (int)st, out, (int)want);
        return false;
    }
    return true;
}

#define SHOWS(d, p, dec, w) do { checks++; if (!shows(d, p, dec, w)) failed++; } while (0)
#define SAYS(d, p, dec, s) do { checks++; if (!says(d, p, dec, s)) failed++; } while (0)

static void test_values(void)
{
    /* numbers, automatic */
    SHOWS("{\"v\":21.5}", "v", -1, "21.5");
    SHOWS("{\"v\":21.50}", "v", -1, "21.5");
    SHOWS("{\"v\":42}", "v", -1, "42");
    SHOWS("{\"v\":-3}", "v", -1, "-3");
    SHOWS("{\"v\":0}", "v", -1, "0");
    SHOWS("{\"v\":-0}", "v", -1, "0");
    SHOWS("{\"v\":0.1}", "v", -1, "0.1");
    SHOWS("{\"v\":0.30000000000000004}", "v", -1, "0.3");
    SHOWS("{\"v\":1e3}", "v", -1, "1000");
    SHOWS("{\"v\":1.5E+2}", "v", -1, "150");
    SHOWS("{\"v\":123456789012}", "v", -1, "123456789012");
    SHOWS("{\"v\":1e20}", "v", -1, "1e+20");
    SHOWS("{\"v\":0.00001}", "v", -1, "1e-05");
    /* numbers, with decimals */
    SHOWS("{\"v\":21.5}", "v", 0, "22");
    SHOWS("{\"v\":21.4}", "v", 0, "21");
    SHOWS("{\"v\":21.5}", "v", 1, "21.5");
    SHOWS("{\"v\":21.5}", "v", 2, "21.50");
    SHOWS("{\"v\":42}", "v", 1, "42.0");
    SHOWS("{\"v\":21.456}", "v", 1, "21.5");
    SHOWS("{\"v\":21.454}", "v", 2, "21.45");
    SHOWS("{\"v\":-21.456}", "v", 1, "-21.5");
    SHOWS("{\"v\":0.5}", "v", 0, "1");                                       /* a half goes away from zero, not to the even digit */
    SHOWS("{\"v\":2.5}", "v", 0, "3");
    SHOWS("{\"v\":-2.5}", "v", 0, "-3");
    SHOWS("{\"v\":0.25}", "v", 1, "0.3");
    SHOWS("{\"v\":-0.04}", "v", 1, "0.0");                                  /* not "-0.0" */
    SHOWS("{\"v\":-0.4}", "v", 0, "0");
    SHOWS("{\"v\":-0.6}", "v", 0, "-1");
    SHOWS("{\"v\":0.000001}", "v", 6, "0.000001");
    SHOWS("{\"v\":1234567.891}", "v", 2, "1234567.89");
    SHOWS("{\"v\":1e15}", "v", 2, "1e+15");                                 /* too large for decimals to mean anything */
    SHOWS("{\"v\":999999999999999}", "v", 0, "999999999999999");
    SAYS("{\"v\":1e999}", "v", -1, JV_NOT_A_VALUE);
    SAYS("{\"v\":1e999}", "v", 2, JV_NOT_A_VALUE);
    SAYS("{\"v\":12345678901234567890123456789012345678901234567890123456789012345678901234567890}", "v", -1, JV_NOT_A_VALUE);

    /* a text that is a number: unchanged without decimals, rounded with them (Home Assistant states are texts) */
    SHOWS("{\"state\":\"21.53\"}", "state", -1, "21.53");
    SHOWS("{\"state\":\"21.50\"}", "state", -1, "21.50");
    SHOWS("{\"state\":\"21.53\"}", "state", 1, "21.5");
    SHOWS("{\"state\":\"21.5\"}", "state", 0, "22");
    SHOWS("{\"state\":\" 21.5 \"}", "state", 2, "21.50");
    SHOWS("{\"state\":\"-4\"}", "state", 1, "-4.0");
    SHOWS("{\"state\":\"1e2\"}", "state", 1, "100.0");
    SHOWS("{\"state\":\"unavailable\"}", "state", 1, "unavailable");        /* not a number: as it is */
    SHOWS("{\"state\":\"on\"}", "state", 1, "on");
    SHOWS("{\"state\":\"0x1A\"}", "state", 1, "0x1A");
    SHOWS("{\"state\":\"nan\"}", "state", 1, "nan");
    SHOWS("{\"state\":\"inf\"}", "state", 1, "inf");
    SHOWS("{\"state\":\"1,5\"}", "state", 1, "1,5");
    SHOWS("{\"state\":\"007\"}", "state", 1, "007");                        /* not JSON number grammar: left alone */
    SHOWS("{\"state\":\"+5\"}", "state", 1, "+5");
    SHOWS("{\"state\":\"5.\"}", "state", 1, "5.");
    SHOWS("{\"state\":\"21.5 °C\"}", "state", 1, "21.5 °C");
    SHOWS("{\"state\":\"1e999\"}", "state", 1, "1e999");                    /* too large for a number: shown as the text */

    /* booleans */
    SHOWS("{\"v\":true}", "v", -1, "on");
    SHOWS("{\"v\":false}", "v", -1, "off");
    SHOWS("{\"v\":true}", "v", 2, "on");
    SHOWS("true", "", -1, "on");

    /* texts */
    SHOWS("{\"v\":\"Living room\"}", "v", -1, "Living room");
    SHOWS("{\"v\":\"  padded  \"}", "v", -1, "padded");
    SHOWS("{\"v\":\"a\\nb\\tc\"}", "v", -1, "a b c");
    SHOWS("{\"v\":\"caf\\u00e9 \\u20ac\"}", "v", -1, "café €");
    SHOWS("{\"v\":\"0123456789012345678901234567890123456789\"}", "v", -1, "0123456789012345678901234567890123456789");   /* 40: whole */
    SHOWS("{\"v\":\"01234567890123456789012345678901234567890\"}", "v", -1, "0123456789012345678901234567890123456...");    /* 41: cut */
    SHOWS("{\"v\":\"0123456789012345678901234567890123 56789 abcdefghij\"}", "v", -1, "0123456789012345678901234567890123 56...");
    SHOWS("{\"v\":\"0123456789012345678901234567890123456 789 abc\"}", "v", -1, "0123456789012345678901234567890123456...");
    /* a long text of two-byte characters is cut on a character */
    {
        char doc[200];
        char *q = doc + sprintf(doc, "{\"v\":\"");
        for (int i = 0; i < 30; i++)
            q += sprintf(q, "é");
        strcpy(q, "\"}");
        char out[JV_TEXT_MAX];
        CHECK(fmt_doc(doc, "v", -1, out) == JV_OK);
        CHECK(strlen(out) <= JV_VALUE_SHOWN && strcmp(out + strlen(out) - 3, "...") == 0);
        for (size_t i = 0; i + 3 < strlen(out); i += 2)
            CHECK((unsigned char)out[i] == 0xC3 && (unsigned char)out[i + 1] == 0xA9);
        CHECK((strlen(out) - 3) % 2 == 0);
    }
    /* a text longer than the reader keeps (more than 95 bytes) */
    {
        char doc[300];
        char *q = doc + sprintf(doc, "{\"v\":\"");
        for (int i = 0; i < 200; i++)
            *q++ = 'a' + i % 26;
        strcpy(q, "\"}");
        char out[JV_TEXT_MAX];
        CHECK(fmt_doc(doc, "v", -1, out) == JV_OK && strlen(out) == JV_VALUE_SHOWN && strcmp(out + 37, "...") == 0);
    }
    SAYS("{\"v\":\"\"}", "v", -1, JV_NO_VALUE);
    SAYS("{\"v\":\"   \"}", "v", -1, JV_NO_VALUE);
    SAYS("{\"v\":null}", "v", -1, JV_NO_VALUE);

    /* what is not a value */
    SAYS("{\"v\":{\"a\":1}}", "v", -1, JV_NOT_A_VALUE);
    SAYS("{\"v\":[1,2]}", "v", -1, JV_NOT_A_VALUE);
    SAYS("{\"v\":{}}", "v", -1, JV_NOT_A_VALUE);
    SAYS("[1,2]", "", -1, JV_NOT_A_VALUE);                                  /* an empty path is the document itself */
    SHOWS("42", "", -1, "42");
    SHOWS("\"x\"", "$", -1, "x");

    /* the way it goes wrong */
    SAYS("{\"v\":1}", "w", -1, JV_PATH_NOT_FOUND);
    SAYS("{\"v\":1}", "v.w", -1, JV_PATH_NOT_FOUND);
    SAYS("{\"v\":[1]}", "v[3]", -1, JV_PATH_NOT_FOUND);
    SAYS("<html>nope</html>", "v", -1, JV_NOT_JSON);
    SAYS("", "v", -1, JV_NOT_JSON);
    SAYS("{\"v\":1", "v", -1, JV_NOT_JSON);
    SAYS("{\"v\":1} trailing", "v", -1, JV_NOT_JSON);

    /* jv_read with no body */
    jv_line_t line;
    memset(&line, 0, sizeof line);
    char out[JV_TEXT_MAX];
    CHECK(jv_read(NULL, 0, &line, -1, out, sizeof out) == JV_NOT_JSON && out[0] == '\0');
    CHECK(jv_read("x", 0, &line, -1, out, sizeof out) == JV_NOT_JSON);

    /* a document like the ones of Home Assistant and ESPHome */
    static const char *ha = "{\"entity_id\":\"sensor.living_temperature\",\"state\":\"21.53\",\"attributes\":{\"unit_of_measurement\":\"°C\","
        "\"friendly_name\":\"Living room temperature\",\"device_class\":\"temperature\"},\"last_changed\":\"2026-12-15T09:12:44.123456+00:00\"}";
    SHOWS(ha, "state", 1, "21.5");
    SHOWS(ha, "attributes.unit_of_measurement", -1, "°C");
    SHOWS(ha, "attributes.friendly_name", -1, "Living room temperature");
    SAYS(ha, "attributes.battery", -1, JV_PATH_NOT_FOUND);
    static const char *esphome = "{\"id\":\"sensor-temperature\",\"value\":21.53,\"state\":\"21.5 °C\"}";
    SHOWS(esphome, "value", 1, "21.5");
    SHOWS(esphome, "state", 1, "21.5 °C");
    static const char *list = "{\"data\":[{\"price\":{\"eur\":98234.5}},{\"price\":{\"eur\":1.5}}]}";
    SHOWS(list, "data[0].price.eur", 0, "98235");
    SHOWS(list, "$.data[1].price.eur", 2, "1.50");

    /* jv_format with a buffer that is too small is refused, not written */
    jp_value_t v;
    memset(&v, 0, sizeof v);
    v.type = JP_BOOL;
    char tiny[8] = "xxxxxxx";
    CHECK(jv_format(&v, -1, tiny, sizeof tiny) == JV_NO_MEMORY && strcmp(tiny, "xxxxxxx") == 0);
}

/* ------------------------------------------------------------------ states */

static void test_states(void)
{
    char buf[32];
    CHECK(jv_state_from_fetch(JV_FETCH_DONE, 200, true) == JV_OK);
    CHECK(jv_state_from_fetch(JV_FETCH_DONE, 204, true) == JV_OK);
    CHECK(jv_state_from_fetch(JV_FETCH_DONE, 299, true) == JV_OK);
    CHECK(jv_state_from_fetch(JV_FETCH_DONE, 301, true) == JV_HTTP);
    CHECK(jv_state_from_fetch(JV_FETCH_DONE, 401, true) == JV_HTTP);
    CHECK(jv_state_from_fetch(JV_FETCH_DONE, 404, true) == JV_HTTP);
    CHECK(jv_state_from_fetch(JV_FETCH_DONE, 500, true) == JV_HTTP);
    CHECK(jv_state_from_fetch(JV_FETCH_DONE, -1, true) == JV_HTTP);
    CHECK(jv_state_from_fetch(JV_FETCH_TOO_BIG, 200, true) == JV_TOO_LARGE);
    CHECK(jv_state_from_fetch(JV_FETCH_TOO_BIG, -1, false) == JV_TOO_LARGE);
    CHECK(jv_state_from_fetch(JV_FETCH_NO_MEMORY, 200, true) == JV_NO_MEMORY);
    CHECK(jv_state_from_fetch(JV_FETCH_BAD_ARGS, -1, true) == JV_BAD_ADDRESS);
    CHECK(jv_state_from_fetch(JV_FETCH_FAILED, -1, false) == JV_NO_NETWORK);
    CHECK(jv_state_from_fetch(JV_FETCH_FAILED, -1, true) == JV_NO_ANSWER);
    CHECK(jv_state_from_extract(JP_FOUND) == JV_OK && jv_state_from_extract(JP_NOT_FOUND) == JV_PATH_NOT_FOUND);
    CHECK(jv_state_from_extract(JP_NOT_JSON) == JV_NOT_JSON && jv_state_from_extract(JP_TOO_DEEP) == JV_TOO_DEEP);

    CHECK(strcmp(jv_state_text(JV_NO_ADDRESS, 0, buf, sizeof buf), "No address") == 0);
    CHECK(strcmp(jv_state_text(JV_NO_NETWORK, 0, buf, sizeof buf), "No network") == 0);
    CHECK(strcmp(jv_state_text(JV_HTTP, 401, buf, sizeof buf), "HTTP 401") == 0);
    CHECK(strcmp(jv_state_text(JV_HTTP, 503, buf, sizeof buf), "HTTP 503") == 0);
    CHECK(strcmp(jv_state_text(JV_HTTP, -1, buf, sizeof buf), "HTTP error") == 0);
    CHECK(strcmp(jv_state_text(JV_HTTP, 401, NULL, 0), "HTTP error") == 0);
    CHECK(strcmp(jv_state_text(JV_NOT_JSON, 0, buf, sizeof buf), "Not JSON") == 0);
    CHECK(strcmp(jv_state_text(JV_PATH_NOT_FOUND, 0, buf, sizeof buf), "Path not found") == 0);
    CHECK(strcmp(jv_state_text(JV_TOO_LARGE, 0, buf, sizeof buf), "Response too large") == 0);
    /* every state has words, none says "Loading", and a value state is never an empty text */
    for (int s = 0; s <= JV_NO_MEMORY; s++)
    {
        const char *t = jv_state_text((jv_state_t)s, 500, buf, sizeof buf);
        CHECK(t != NULL && t[0] != '\0' && strstr(t, "Loading") == NULL && strlen(t) < JV_TEXT_MAX);
    }
}

/* ------------------------------------------------------------------ layout */

static bool known_px(uint8_t px)
{
    static const uint8_t ok[] = { 14, 16, 18, 22, 24, 28, 32, 48, 64 };
    for (size_t i = 0; i < sizeof ok; i++)
        if (ok[i] == px)
            return true;
    return false;
}

static void test_style(void)
{
    const uint16_t sizes[][2] = { { 200, 120 }, { 240, 120 }, { 320, 200 }, { 400, 240 }, { 400, 480 }, { 800, 480 }, { 704, 464 }, { 240, 480 }, { 100, 60 }, { 10, 10 } };
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++)
        for (uint8_t rows = 1; rows <= JV_LINES; rows++)
        {
            const jv_style_t s = jv_style(rows, sizes[i][0], sizes[i][1]);
            CHECK(known_px(s.value_px) && known_px(s.label_px) && known_px(s.unit_px) && known_px(s.message_px));
            CHECK(s.row_h >= 1);
            CHECK(s.unit_px <= s.value_px || s.value_px <= 22);
            CHECK(s.message_px <= 24);
            if (sizes[i][1] >= 120 && sizes[i][1] > 16 + 60 * rows)
                CHECK((int)(s.value_px * 117 / 100) <= s.row_h);          /* a value fits its row when the row has room */
        }
    /* more lines never make the value larger, and a taller box never makes it smaller */
    for (uint8_t rows = 1; rows < JV_LINES; rows++)
        CHECK(jv_style(rows + 1, 400, 240).value_px <= jv_style(rows, 400, 240).value_px);
    for (uint16_t h = 100; h < 480; h += 10)
        CHECK(jv_style(2, 400, (uint16_t)(h + 10)).value_px >= jv_style(2, 400, h).value_px);
    /* a default box with four lines: rows of 56 px, side by side, a value of 32 px */
    jv_style_t s = jv_style(4, 400, 240);
    CHECK(s.row_h == 56 && !s.stacked && s.value_px == 32);
    s = jv_style(1, 800, 480);
    CHECK(s.row_h == 464 && s.stacked && s.value_px == 64);
    s = jv_style(2, 400, 240);
    CHECK(s.row_h == 112 && s.stacked);
    CHECK(jv_style(0, 400, 240).row_h == jv_style(1, 400, 240).row_h);       /* 0 rows is read as 1 */
    CHECK(jv_style(9, 400, 240).row_h == jv_style(4, 400, 240).row_h);       /* more than the lines is read as the lines */
}

int main(void)
{
    test_plan();
    test_values();
    test_states();
    test_style();
    printf("json_value_logic: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
