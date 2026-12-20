/* The caps of the bodies against the biggest REAL bodies: what the app can send at most, built from the limits the firmware itself
 * has for every setting (json_value_logic.h, https_url.h). The caps (http_body.h) and the depth (json_limits.h) must never refuse
 * one of them, with a margin: a body refused here is a request of the app that would answer 400. */
#include "http_body.h"
#include "json_limits.h"
#include "json_value_logic.h"
#include "https_url.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("  FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char *fill(size_t n, char c)
{
    char *s = malloc(n + 1);
    memset(s, c, n);
    s[n] = '\0';
    return s;
}

/* one json_value widget with every setting at the longest the firmware reads, as the app sends it (PUT /api/ui/widgets) */
static size_t json_value_widget(char *out, size_t cap)
{
    char *label = fill(JV_LABEL_MAX, 'l'), *url = fill(HTTPS_URL_MAX_LEN, 'u'), *path = fill(JV_PATH_MAX, 'p');
    char *unit = fill(JV_UNIT_MAX, 'x'), *auth = fill(JV_AUTH_MAX, 'a');
    size_t n = (size_t)snprintf(out, cap, "{\"id\":\"json_value\",\"action\":0,\"pos\":{\"x\":8,\"y\":8},\"size\":{\"width\":400,\"height\":300},"
                                          "\"update_interval\":\"15m\",\"update_schedule\":{\"start\":\"00:00\",\"end\":\"00:00\"},\"config\":{");
    for (int i = 1; i <= JV_LINES; i++)
        n += (size_t)snprintf(out + n, cap - n, "\"label_%d\":\"%s\",\"url_%d\":\"%s\",\"path_%d\":\"%s\",\"unit_%d\":\"%s\",\"decimals_%d\":\"4\",",
                              i, label, i, url, i, path, i, unit, i);
    n += (size_t)snprintf(out + n, cap - n, "\"authorization\":\"%s\"}}", auth);
    free(label); free(url); free(path); free(unit); free(auth);
    return n;
}

int main(void)
{
    /* PUT /api/ui/widgets: 4 widgets as big as the biggest (MAX_WIDGETS_QUEUE is 4), then 8 */
    for (int widgets = 4; widgets <= 8; widgets += 4)
    {
        char one[8192], *body = malloc((size_t)widgets * sizeof(one) + 8);
        size_t w = json_value_widget(one, sizeof(one));
        size_t n = 0;
        body[n++] = '[';
        for (int i = 0; i < widgets; i++)
        {
            if (i) body[n++] = ',';
            memcpy(body + n, one, w);
            n += w;
        }
        body[n++] = ']';
        body[n] = '\0';
        printf("  %d json_value widgets: one is %zu bytes, the body %zu bytes (cap %d)\n", widgets, w, n, HTTP_BODY_MAX_WIDGETS);
        CHECK(n <= HTTP_BODY_MAX_WIDGETS, "%d widgets: %zu bytes over the cap", widgets, n);
        if (widgets == 4)       /* the real maximum of a screen (the queue holds 4): at least 2.5 times of room */
            CHECK(n * 5 / 2 <= (size_t)HTTP_BODY_MAX_WIDGETS, "4 widgets: %zu bytes, less than 2.5 times below the cap", n);
        CHECK(json_depth_within(body, 3), "the depth of a real body is 3 (array, widget, config)");
        CHECK(!json_depth_within(body, 2), "...and not less (the test would measure nothing)");
        CHECK(json_depth_within(body, JSON_DEPTH_MAX / 4), "JSON_DEPTH_MAX is at least 4 times the depth of the real body");
        free(body);
    }

    /* the Wi-Fi body at its worst: 32 bytes of SSID and 64 of password, every character written as a \uXXXX escape */
    {
        char body[2048];
        size_t n = (size_t)snprintf(body, sizeof(body), "{\"ssid\":\"");
        for (int i = 0; i < 32; i++) n += (size_t)snprintf(body + n, sizeof(body) - n, "\\u00e9");
        n += (size_t)snprintf(body + n, sizeof(body) - n, "\",\"password\":\"");
        for (int i = 0; i < 64; i++) n += (size_t)snprintf(body + n, sizeof(body) - n, "\\u0041");
        n += (size_t)snprintf(body + n, sizeof(body) - n, "\"}");
        printf("  Wi-Fi body, every character escaped: %zu bytes (cap %d)\n", n, HTTP_BODY_MAX_SMALL);
        CHECK(n <= HTTP_BODY_MAX_SMALL, "%zu bytes", n);
        CHECK(json_depth_within(body, 1), "an object");
    }
    /* the other small bodies */
    {
        const char *ota = "{\"size\":2338080,\"session_id\":\"app-1797768201532-a1b2c3d4e5f6\"}";
        const char *info = "{\"device_name\":\"EKOS salon 1234567890123456\",\"hostname\":\"ekos-salon.local\"}";
        CHECK(strlen(ota) * 8 <= HTTP_BODY_MAX_SMALL, "ota/start");
        CHECK(strlen(info) * 6 <= HTTP_BODY_MAX_SMALL, "device-info");
    }
    printf("test_body_caps: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
