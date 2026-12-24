/* Host test of the body of POST /api/system/config/touch-wake and of the answers (cfg_touch_wake_body.c with cJSON, json_limits.c and the
 * pure part of the touch_wake component): what is accepted, what each 400 says, how a request is merged with the stored setting, the
 * JSON the board sends, the round trip from what it sends to what it accepts, and that nothing leaks or overflows on hostile bodies.
 * (The access rule of the route is in test_http_route.c.) */
#include "cfg_touch_wake_body.h"
#include "cJSON.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define MIN(h, m) ((uint16_t)((h) * 60 + (m)))

static bool parse(const char *body, touch_wake_request_t *r, char *why)
{
    memset(r, 0x5a, sizeof(*r));
    why[0] = '\0';
    return cfg_touch_wake_body_parse(body, r, why, CFG_TOUCH_WAKE_WHY_MAX);
}

static void refuses(const char *body, const char *msg)
{
    touch_wake_request_t r;
    char why[CFG_TOUCH_WAKE_WHY_MAX];
    bool ok = parse(body, &r, why);
    CHECK(!ok, "refused: %.80s", body);
    CHECK(strcmp(why, msg) == 0, "message for %.80s: '%s' (wanted '%s')", body, why, msg);
    unsigned char *b = (unsigned char *)&r;
    int untouched = 1;
    for (size_t i = 0; i < sizeof(r); i++)
        if (b[i] != 0x5a) untouched = 0;
    CHECK(untouched, "request untouched on a refusal: %.80s", body);
}

static touch_wake_request_t accepts(const char *body)
{
    touch_wake_request_t r;
    char why[CFG_TOUCH_WAKE_WHY_MAX];
    bool ok = parse(body, &r, why);
    CHECK(ok, "accepted: %.80s (%s)", body, why);
    if (!ok)
        memset(&r, 0, sizeof(r));
    return r;
}

static void test_parse_good(void)
{
    touch_wake_request_t r = accepts("{\"enabled\":true}");
    CHECK(r.has_enabled && r.enabled && !r.has_ranges && r.count == 0, "enabled only");
    r = accepts("{\"enabled\":false}");
    CHECK(r.has_enabled && !r.enabled && !r.has_ranges, "disabled only");
    r = accepts("{\"ranges\":[]}");
    CHECK(!r.has_enabled && r.has_ranges && r.count == 0, "empty list");
    r = accepts("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\"}]}");
    CHECK(!r.has_enabled && r.has_ranges && r.count == 1 && r.ranges[0].start == MIN(6, 0) && r.ranges[0].end == MIN(8, 0) && r.ranges[0].days == 0, "one range, no days");
    r = accepts("{\"enabled\":true,\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\"},{\"start\":\"19:00\",\"end\":\"20:30\",\"days\":[\"mon\",\"tue\",\"wed\",\"thu\",\"fri\"]}]}");
    CHECK(r.has_enabled && r.enabled && r.has_ranges && r.count == 2 && r.ranges[1].start == MIN(19, 0) && r.ranges[1].end == MIN(20, 30) && r.ranges[1].days == 0x1F, "two ranges, weekdays");
    r = accepts("{\"ranges\":[{\"start\":\"00:00\",\"end\":\"24:00\"}]}");
    CHECK(r.ranges[0].start == 0 && r.ranges[0].end == 1440, "whole day");
    r = accepts("{\"ranges\":[{\"start\":\"22:00\",\"end\":\"02:00\",\"days\":[\"sat\",\"fri\"]}]}");
    CHECK(r.ranges[0].start == MIN(22, 0) && r.ranges[0].end == MIN(2, 0) && r.ranges[0].days == 0x30, "midnight, the days in any order");
    r = accepts("{\"ranges\":[{\"start\":\"23:59\",\"end\":\"00:01\"}]}");
    CHECK(r.ranges[0].start == 1439 && r.ranges[0].end == 1, "23:59 to 00:01");
    r = accepts("{\"ranges\":[{\"start\":\"00:00\",\"end\":\"00:01\",\"days\":[\"sun\",\"mon\",\"tue\",\"wed\",\"thu\",\"fri\",\"sat\"]}]}");
    CHECK(r.ranges[0].days == 0x7F, "the seven days");
    /* eight ranges */
    {
        char body[1024] = "{\"ranges\":[";
        for (int i = 0; i < 8; i++)
        {
            char one[64];
            snprintf(one, sizeof(one), "%s{\"start\":\"%02d:00\",\"end\":\"%02d:30\"}", i ? "," : "", i, i);
            strcat(body, one);
        }
        strcat(body, "]}");
        r = accepts(body);
        CHECK(r.count == 8 && r.ranges[7].start == MIN(7, 0) && r.ranges[7].end == MIN(7, 30), "eight ranges");
    }
    /* what is allowed around and beside */
    r = accepts("  {\n  \"enabled\" : true ,\n  \"ranges\" : [ { \"start\" : \"06:00\" , \"end\" : \"08:00\" } ]\n}  ");
    CHECK(r.has_enabled && r.count == 1, "indented");
    r = accepts("{\"future\":{\"a\":[1,2]},\"enabled\":true,\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\",\"label\":\"x\",\"days\":[\"mon\"],\"more\":null}]}");
    CHECK(r.has_enabled && r.count == 1 && r.ranges[0].days == 1, "unknown keys ignored, in the body and in a range");
    r = accepts("{\"enabled\":false,\"enabled\":true}");
    CHECK(r.has_enabled && !r.enabled, "a repeated key: the first");
    r = accepts("{\"ranges\":[{\"start\":\"\\u0030\\u0036:00\",\"end\":\"08:00\"}]}");
    CHECK(r.ranges[0].start == MIN(6, 0), "an escaped digit is a digit");
    r = accepts("{\"enabled\":true}   trailing text is not looked at");
    CHECK(r.has_enabled, "text after the object is ignored, as on every other route");
}

static void test_parse_refused(void)
{
    const char *J = "Invalid JSON";
    refuses("", J);
    refuses("   ", J);
    refuses("not json", J);
    refuses("{", J);
    refuses("{\"enabled\":true", J);
    refuses("{\"enabled\":}", J);
    refuses("[]", J);
    refuses("[{\"enabled\":true}]", J);
    refuses("\"enabled\"", J);
    refuses("12", J);
    refuses("null", J);
    refuses("true", J);

    refuses("{}", "enabled or ranges is required");
    refuses("{\"other\":1}", "enabled or ranges is required");
    refuses("{\"Enabled\":true}", "enabled or ranges is required");
    refuses("{\"ENABLED\":true,\"Ranges\":[]}", "enabled or ranges is required");

    const char *E = "enabled must be true or false";
    refuses("{\"enabled\":\"true\"}", E);
    refuses("{\"enabled\":1}", E);
    refuses("{\"enabled\":0}", E);
    refuses("{\"enabled\":null}", E);
    refuses("{\"enabled\":[true]}", E);
    refuses("{\"enabled\":{}}", E);
    refuses("{\"enabled\":\"\"}", E);

    const char *A = "ranges must be an array";
    refuses("{\"ranges\":{}}", A);
    refuses("{\"ranges\":null}", A);
    refuses("{\"ranges\":\"06:00-08:00\"}", A);
    refuses("{\"ranges\":1}", A);
    refuses("{\"ranges\":true}", A);
    refuses("{\"enabled\":true,\"ranges\":{\"start\":\"06:00\",\"end\":\"08:00\"}}", A);
    /* the first fault is the one reported: enabled before ranges */
    refuses("{\"enabled\":1,\"ranges\":{}}", E);

    {
        char body[1024] = "{\"ranges\":[";
        for (int i = 0; i < 9; i++)
        {
            char one[64];
            snprintf(one, sizeof(one), "%s{\"start\":\"%02d:00\",\"end\":\"%02d:30\"}", i ? "," : "", i, i);
            strcat(body, one);
        }
        strcat(body, "]}");
        refuses(body, "ranges holds at most 8 ranges");
        /* nine empty objects: refused for the count before the entries are looked at */
        refuses("{\"ranges\":[{},{},{},{},{},{},{},{},{}]}", "ranges holds at most 8 ranges");
    }

    refuses("{\"ranges\":[1]}", "range 1 must be an object");
    refuses("{\"ranges\":[null]}", "range 1 must be an object");
    refuses("{\"ranges\":[\"06:00\"]}", "range 1 must be an object");
    refuses("{\"ranges\":[[\"06:00\",\"08:00\"]]}", "range 1 must be an object");
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\"},true]}", "range 2 must be an object");

    const char *S = "range 1 start must be HH:MM";
    refuses("{\"ranges\":[{\"end\":\"08:00\"}]}", S);
    refuses("{\"ranges\":[{\"start\":600,\"end\":\"08:00\"}]}", S);
    refuses("{\"ranges\":[{\"start\":null,\"end\":\"08:00\"}]}", S);
    refuses("{\"ranges\":[{\"start\":\"6:00\",\"end\":\"08:00\"}]}", S);
    refuses("{\"ranges\":[{\"start\":\"06:00:00\",\"end\":\"08:00\"}]}", S);
    refuses("{\"ranges\":[{\"start\":\"24:00\",\"end\":\"08:00\"}]}", S);
    refuses("{\"ranges\":[{\"start\":\"23:60\",\"end\":\"08:00\"}]}", S);
    refuses("{\"ranges\":[{\"start\":\"6h00\",\"end\":\"08:00\"}]}", S);
    refuses("{\"ranges\":[{\"start\":\" 06:00\",\"end\":\"08:00\"}]}", S);
    refuses("{\"ranges\":[{\"start\":\"\",\"end\":\"08:00\"}]}", S);
    refuses("{\"ranges\":[{\"start\":\"06:00\\n\",\"end\":\"08:00\"}]}", S);
    refuses("{\"ranges\":[{\"start\":[\"06:00\"],\"end\":\"08:00\"}]}", S);
    refuses("{\"ranges\":[{\"Start\":\"06:00\",\"end\":\"08:00\"}]}", S);

    const char *N = "range 1 end must be HH:MM or 24:00";
    refuses("{\"ranges\":[{\"start\":\"06:00\"}]}", N);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":800}]}", N);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"00:00\"}]}", N);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"24:01\"}]}", N);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"25:00\"}]}", N);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"8:00\"}]}", N);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":null}]}", N);
    /* start is looked at before end, end before the comparison */
    refuses("{\"ranges\":[{\"start\":\"x\",\"end\":\"y\"}]}", S);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"y\"}]}", N);

    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"06:00\"}]}", "range 1 start and end must differ");
    refuses("{\"ranges\":[{\"start\":\"00:00\",\"end\":\"24:00\"},{\"start\":\"23:59\",\"end\":\"23:59\"}]}", "range 2 start and end must differ");

    const char *D = "range 1 days must be 1 to 7 different days (mon to sun)";
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\",\"days\":[]}]}", D);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\",\"days\":\"mon\"}]}", D);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\",\"days\":null}]}", D);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\",\"days\":{}}]}", D);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\",\"days\":[\"mon\",\"mon\"]}]}", D);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\",\"days\":[\"Mon\"]}]}", D);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\",\"days\":[\"monday\"]}]}", D);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\",\"days\":[1]}]}", D);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\",\"days\":[null]}]}", D);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\",\"days\":[\"mon\",\"tue\",\"wed\",\"thu\",\"fri\",\"sat\",\"sun\",\"mon\"]}]}", D);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\",\"days\":[\"mon\",\"xyz\"]}]}", D);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\",\"days\":[\"\"]}]}", D);
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\",\"days\":[[\"mon\"]]}]}", D);

    /* the message counts the range from 1 */
    refuses("{\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\"},{\"start\":\"06:00\",\"end\":\"08:00\"},{\"start\":\"06:00\",\"end\":\"x\"}]}", "range 3 end must be HH:MM or 24:00");
    refuses("{\"enabled\":true,\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\"},{\"start\":\"19:00\",\"end\":\"7pm\"}]}", "range 2 end must be HH:MM or 24:00");
}

static void test_parse_hostile(void)
{
    touch_wake_request_t r;
    char why[CFG_TOUCH_WAKE_WHY_MAX];

    /* deeper than the limit: refused as JSON, whatever is inside (the body is 2048 bytes at most) */
    for (int depth = 17; depth <= 1000; depth += (depth < 40 ? 1 : 97))
    {
        char *body = malloc((size_t)depth * 2 + 64);
        char *p = body;
        p += sprintf(p, "{\"enabled\":true,\"future\":");
        for (int i = 0; i < depth; i++) *p++ = '[';
        for (int i = 0; i < depth; i++) *p++ = ']';
        p += sprintf(p, "}");
        CHECK(!parse(body, &r, why) && strcmp(why, "Invalid JSON") == 0, "depth %d is refused", depth);
        free(body);
    }
    /* at the limit (the object is 1, so 15 arrays more): accepted */
    {
        char body[128];
        char *p = body;
        p += sprintf(p, "{\"enabled\":true,\"future\":");
        for (int i = 0; i < 15; i++) *p++ = '[';
        for (int i = 0; i < 15; i++) *p++ = ']';
        sprintf(p, "}");
        CHECK(parse(body, &r, why), "depth 16 is accepted (%s)", why);
    }
    /* brackets inside a string do not count */
    CHECK(parse("{\"enabled\":true,\"x\":\"[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[\"}", &r, why), "brackets in a string");
    /* a string of 2000 characters, a day name of 2000 characters */
    {
        char *body = malloc(4096);
        char *p = body;
        p += sprintf(p, "{\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\",\"days\":[\"");
        for (int i = 0; i < 2000; i++) *p++ = 'a';
        sprintf(p, "\"]}]}");
        CHECK(!parse(body, &r, why) && strstr(why, "days must be") != NULL, "a long day name");
        p = body;
        p += sprintf(p, "{\"ranges\":[{\"start\":\"");
        for (int i = 0; i < 2000; i++) *p++ = '1';
        sprintf(p, "\",\"end\":\"08:00\"}]}");
        CHECK(!parse(body, &r, why) && strstr(why, "start must be") != NULL, "a long start");
        free(body);
    }
    /* a list of days of 600 entries */
    {
        char *body = malloc(8192);
        char *p = body;
        p += sprintf(p, "{\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\",\"days\":[");
        for (int i = 0; i < 600; i++) p += sprintf(p, "%s\"mon\"", i ? "," : "");
        sprintf(p, "]}]}");
        CHECK(!parse(body, &r, why) && strstr(why, "days must be") != NULL, "600 days");
        free(body);
    }
    /* an embedded NUL ends the text: what follows is not read */
    {
        const char body[] = "{\"enabled\":true}\0{\"x\":[";
        CHECK(parse(body, &r, why), "a NUL ends the body");
    }
    /* random bytes and random cuts of a good body never crash and never leak (ASan, LSan) */
    {
        const char *good = "{\"enabled\":true,\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\",\"days\":[\"mon\",\"tue\"]},{\"start\":\"22:00\",\"end\":\"24:00\"}]}";
        size_t n = strlen(good);
        for (size_t cut = 0; cut <= n; cut++)
        {
            char tmp[256];
            memcpy(tmp, good, cut);
            tmp[cut] = '\0';
            parse(tmp, &r, why);
        }
        unsigned seed = 7;
        int accepted = 0;
        for (int k = 0; k < 20000; k++)
        {
            char tmp[256];
            memcpy(tmp, good, n + 1);
            int flips = 1 + (int)(seed % 3);
            for (int f = 0; f < flips; f++)
            {
                seed = seed * 1103515245u + 12345u;
                size_t at = (seed >> 8) % n;
                seed = seed * 1103515245u + 12345u;
                tmp[at] = (char)(seed >> 16);
                if (tmp[at] == '\0') tmp[at] = ' ';
            }
            if (parse(tmp, &r, why))
                accepted++;
            else
                CHECK(why[0] != '\0', "a refusal always says why");
        }
        CHECK(accepted > 0 && accepted < 20000, "the mutations are a mix of accepted and refused (%d)", accepted);
    }
}

/* ---------------------------------------------------------------------------------------------------------------- apply */

static touch_wake_cfg_t cfg_of(bool enabled, int count)
{
    touch_wake_cfg_t c;
    touch_wake_cfg_default(&c);
    c.enabled = enabled;
    c.count = (uint8_t)count;
    for (int i = 0; i < count; i++)
        c.ranges[i] = (touch_wake_range_t){ MIN(6 + i, 0), MIN(8 + i, 0), 0 };
    return c;
}

static bool same(const touch_wake_cfg_t *a, const touch_wake_cfg_t *b)
{
    if (a->enabled != b->enabled || a->count != b->count)
        return false;
    for (int i = 0; i < a->count; i++)
        if (a->ranges[i].start != b->ranges[i].start || a->ranges[i].end != b->ranges[i].end || a->ranges[i].days != b->ranges[i].days)
            return false;
    return true;
}

static bool apply(const touch_wake_cfg_t *stored, const char *body, bool available, touch_wake_cfg_t *out, char *why)
{
    touch_wake_request_t r;
    char w[CFG_TOUCH_WAKE_WHY_MAX];
    bool ok = parse(body, &r, w);
    CHECK(ok, "the body of the apply test: %s", body);
    if (!ok)
        return false;
    memset(out, 0x77, sizeof(*out));
    why[0] = '\0';
    return cfg_touch_wake_apply(stored, &r, available, out, why, CFG_TOUCH_WAKE_WHY_MAX);
}

static void test_apply(void)
{
    touch_wake_cfg_t out, none = cfg_of(false, 0), on2 = cfg_of(true, 2), off2 = cfg_of(false, 2);
    char why[CFG_TOUCH_WAKE_WHY_MAX];
    const char *R = "{\"start\":\"09:00\",\"end\":\"10:00\"}";
    char body[256];

    /* from nothing */
    CHECK(!apply(&none, "{\"enabled\":true}", true, &out, why) && strcmp(why, "enabled needs at least one range") == 0, "on with no range at all: '%s'", why);
    snprintf(body, sizeof(body), "{\"enabled\":true,\"ranges\":[%s]}", R);
    CHECK(apply(&none, body, true, &out, why) && out.enabled && out.count == 1 && out.ranges[0].start == MIN(9, 0), "on with a range");
    snprintf(body, sizeof(body), "{\"ranges\":[%s]}", R);
    CHECK(apply(&none, body, true, &out, why) && !out.enabled && out.count == 1, "a range, still off");
    CHECK(apply(&none, "{\"enabled\":false}", true, &out, why) && same(&out, &none), "off stays off");
    CHECK(apply(&none, "{\"ranges\":[]}", true, &out, why) && same(&out, &none), "an empty list on an empty list");
    snprintf(body, sizeof(body), "{\"enabled\":false,\"ranges\":[%s]}", R);
    CHECK(apply(&none, body, true, &out, why) && !out.enabled && out.count == 1, "off with a range");
    CHECK(!apply(&none, "{\"enabled\":true,\"ranges\":[]}", true, &out, why) && strcmp(why, "enabled needs at least one range") == 0, "on with an empty list");

    /* switch on and off without sending the hours: the list is kept */
    CHECK(apply(&off2, "{\"enabled\":true}", true, &out, why) && out.enabled && out.count == 2 && same(&out, &on2), "on again, the hours are kept");
    CHECK(apply(&on2, "{\"enabled\":false}", true, &out, why) && !out.enabled && out.count == 2 && same(&out, &off2), "off, the hours are kept");
    CHECK(apply(&on2, "{\"enabled\":true}", true, &out, why) && same(&out, &on2), "on on on");

    /* replace the list */
    snprintf(body, sizeof(body), "{\"ranges\":[%s]}", R);
    CHECK(apply(&on2, body, true, &out, why) && out.enabled && out.count == 1 && out.ranges[0].start == MIN(9, 0), "the list is replaced, not added to, and stays on");
    CHECK(!apply(&on2, "{\"ranges\":[]}", true, &out, why) && strcmp(why, "enabled needs at least one range") == 0, "an empty list while on is refused (the setting would be on with nothing)");
    CHECK(apply(&on2, "{\"enabled\":false,\"ranges\":[]}", true, &out, why) && !out.enabled && out.count == 0, "off and cleared in one request");
    CHECK(apply(&off2, "{\"ranges\":[]}", true, &out, why) && !out.enabled && out.count == 0, "cleared while off");

    /* a board without a touch screen */
    snprintf(body, sizeof(body), "{\"enabled\":true,\"ranges\":[%s]}", R);
    CHECK(!apply(&none, body, false, &out, why) && strcmp(why, "this board has no touch screen that can wake it") == 0, "no touch: on is refused");
    CHECK(!apply(&off2, "{\"enabled\":true}", false, &out, why), "no touch: on with the stored list is refused");
    snprintf(body, sizeof(body), "{\"ranges\":[%s]}", R);
    CHECK(apply(&none, body, false, &out, why) && !out.enabled && out.count == 1, "no touch: the hours alone are stored");
    CHECK(apply(&none, "{\"enabled\":false}", false, &out, why) && same(&out, &none), "no touch: off is fine");
    CHECK(apply(&on2, "{\"enabled\":false}", false, &out, why) && !out.enabled, "no touch: off is fine, whatever was stored");
    snprintf(body, sizeof(body), "{\"ranges\":[%s]}", R);
    CHECK(apply(&on2, body, false, &out, why) && out.enabled, "no touch, on in the flash (another image wrote it): the hours may change");
    /* on with no touch screen wins over the empty list: the first reason */
    CHECK(!apply(&none, "{\"enabled\":true}", false, &out, why) && strcmp(why, "this board has no touch screen that can wake it") == 0, "no touch is said first");

    /* a stored setting that is not valid is refused instead of being propagated */
    touch_wake_cfg_t bad = cfg_of(false, 1);
    bad.ranges[0].end = bad.ranges[0].start;
    CHECK(!apply(&bad, "{\"enabled\":false}", true, &out, why) && strcmp(why, "Invalid touch wake setting") == 0, "an invalid stored setting is not written back");
    snprintf(body, sizeof(body), "{\"ranges\":[%s]}", R);
    CHECK(apply(&bad, body, true, &out, why), "but replacing its list repairs it");

    /* the stored value is never modified */
    touch_wake_cfg_t before = on2;
    apply(&on2, "{\"enabled\":false,\"ranges\":[]}", true, &out, why);
    CHECK(same(&on2, &before), "stored untouched");
}

/* ---------------------------------------------------------------------------------------------------------------- print */

static const char *str(const cJSON *o, const char *k)
{
    const cJSON *i = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(i) ? i->valuestring : NULL;
}

static void test_print(void)
{
    touch_wake_decision_t d;
    memset(&d, 0, sizeof(d));
    char *json;
    cJSON *o;

    /* never set */
    touch_wake_cfg_t c = cfg_of(false, 0);
    d.active = false; d.reason = TOUCH_WAKE_REASON_NONE;
    json = cfg_touch_wake_body_print(&c, true, &d);
    CHECK(strcmp(json, "{\"available\":true,\"enabled\":false,\"ranges\":[],\"max_ranges\":8,\"active\":false}") == 0, "default: %s", json);
    free(json);

    /* the standard variant: no active */
    json = cfg_touch_wake_body_print(&c, false, &d);
    CHECK(strcmp(json, "{\"available\":false,\"enabled\":false,\"ranges\":[],\"max_ranges\":8}") == 0, "no touch screen: %s", json);
    free(json);
    json = cfg_touch_wake_body_print(&c, false, NULL);
    CHECK(strstr(json, "\"active\"") == NULL, "no decision, no active");
    free(json);

    /* on, days, a reason */
    c = cfg_of(true, 0);
    c.count = 2;
    c.ranges[0] = (touch_wake_range_t){ MIN(6, 0), MIN(8, 0), 0 };
    c.ranges[1] = (touch_wake_range_t){ MIN(19, 0), MIN(20, 30), 0x1F };
    d.active = false; d.reason = TOUCH_WAKE_REASON_OUTSIDE_RANGE;
    json = cfg_touch_wake_body_print(&c, true, &d);
    CHECK(strcmp(json, "{\"available\":true,\"enabled\":true,\"ranges\":[{\"start\":\"06:00\",\"end\":\"08:00\"},"
                       "{\"start\":\"19:00\",\"end\":\"20:30\",\"days\":[\"mon\",\"tue\",\"wed\",\"thu\",\"fri\"]}],"
                       "\"max_ranges\":8,\"active\":false,\"inactive_reason\":\"outside_range\"}") == 0, "on, outside: %s", json);
    free(json);

    d.active = true; d.reason = TOUCH_WAKE_REASON_NONE;
    json = cfg_touch_wake_body_print(&c, true, &d);
    o = cJSON_Parse(json);
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "active")) && cJSON_GetObjectItemCaseSensitive(o, "inactive_reason") == NULL, "listening: no reason");
    cJSON_Delete(o); free(json);

    static const touch_wake_reason_t reasons[] = { TOUCH_WAKE_REASON_NO_TIME, TOUCH_WAKE_REASON_BATTERY, TOUCH_WAKE_REASON_TOUCH_ERROR, TOUCH_WAKE_REASON_OUTSIDE_RANGE };
    static const char *const names[] = { "no_time", "battery", "touch_error", "outside_range" };
    for (int i = 0; i < 4; i++)
    {
        d.active = false; d.reason = reasons[i];
        json = cfg_touch_wake_body_print(&c, true, &d);
        o = cJSON_Parse(json);
        const char *got = str(o, "inactive_reason");
        CHECK(got != NULL && strcmp(got, names[i]) == 0, "reason %s: %s", names[i], json);
        cJSON_Delete(o); free(json);
    }
    /* the option off: no reason, even when the decision carries one; unavailable: no reason */
    touch_wake_cfg_t off = c;
    off.enabled = false;
    d.active = false; d.reason = TOUCH_WAKE_REASON_OUTSIDE_RANGE;
    json = cfg_touch_wake_body_print(&off, true, &d);
    CHECK(strstr(json, "inactive_reason") == NULL && strstr(json, "\"enabled\":false") != NULL && strstr(json, "\"active\":false") != NULL, "off: no reason: %s", json);
    free(json);
    json = cfg_touch_wake_body_print(&c, false, &d);
    CHECK(strstr(json, "inactive_reason") == NULL && strstr(json, "\"active\"") == NULL, "unavailable: neither: %s", json);
    free(json);
    /* active without a reason where the decision has none and is not active (cannot happen: not sent) */
    d.active = false; d.reason = TOUCH_WAKE_REASON_NONE;
    json = cfg_touch_wake_body_print(&c, true, &d);
    CHECK(strstr(json, "inactive_reason") == NULL, "no reason, none sent");
    free(json);

    /* 8 ranges, the whole day, the seven days */
    touch_wake_cfg_t big = cfg_of(true, 8);
    big.ranges[7] = (touch_wake_range_t){ 0, 1440, 0x7F };
    d.active = true; d.reason = TOUCH_WAKE_REASON_NONE;
    json = cfg_touch_wake_body_print(&big, true, &d);
    o = cJSON_Parse(json);
    const cJSON *arr = cJSON_GetObjectItemCaseSensitive(o, "ranges");
    CHECK(cJSON_GetArraySize(arr) == 8, "8 ranges");
    const cJSON *last = cJSON_GetArrayItem(arr, 7);
    CHECK(strcmp(str(last, "start"), "00:00") == 0 && strcmp(str(last, "end"), "24:00") == 0 && cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(last, "days")) == 7, "last range 00:00-24:00 on 7 days");
    CHECK(cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(arr, 0), "days") == NULL, "no days when none were sent");
    CHECK(cJSON_GetObjectItemCaseSensitive(o, "max_ranges")->valuedouble == 8, "max_ranges");
    cJSON_Delete(o); free(json);
}

/* What the board sends is what it accepts: GET, then POST of the same ranges, gives the same setting. */
static unsigned rng = 99;
static unsigned rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }

static void test_round_trip(void)
{
    touch_wake_decision_t d;
    memset(&d, 0, sizeof(d));
    for (int k = 0; k < 500; k++)
    {
        touch_wake_cfg_t c;
        touch_wake_cfg_default(&c);
        c.count = (uint8_t)(rnd() % 9);
        for (int i = 0; i < c.count; i++)
        {
            uint16_t s = (uint16_t)(rnd() % 1440), e;
            do { e = (uint16_t)(1 + rnd() % 1440); } while (e == s);
            c.ranges[i] = (touch_wake_range_t){ s, e, (uint8_t)(rnd() % 3 == 0 ? 0 : 1 + rnd() % 127) };
        }
        c.enabled = c.count > 0 && (rnd() & 1);

        char *json = cfg_touch_wake_body_print(&c, true, &d);
        CHECK(json != NULL, "print");
        cJSON *o = cJSON_Parse(json);
        const cJSON *ranges = cJSON_GetObjectItemCaseSensitive(o, "ranges");
        char *rj = cJSON_PrintUnformatted(ranges);
        char *body = malloc(strlen(rj) + 64);
        sprintf(body, "{\"enabled\":%s,\"ranges\":%s}", c.enabled ? "true" : "false", rj);
        touch_wake_cfg_t back, empty = cfg_of(false, 0);
        char why[CFG_TOUCH_WAKE_WHY_MAX];
        bool ok = apply(&empty, body, true, &back, why);
        CHECK(ok && same(&back, &c), "round trip %d: %s (%s)", k, body, why);
        CHECK(strlen(body) <= 2048, "a full body is under HTTP_BODY_MAX_TOUCH_WAKE (%zu)", strlen(body));
        free(body); free(rj); cJSON_Delete(o); free(json);
    }
}

int main(void)
{
    test_parse_good();
    test_parse_refused();
    test_parse_hostile();
    test_apply();
    test_print();
    test_round_trip();
    printf("cfg_touch_wake_body: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
