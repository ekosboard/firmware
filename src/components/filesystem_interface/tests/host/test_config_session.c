/* Host test of config_session.c (pure C): the values of the API, what a stored string reads as, and the decision at
 * the start of a session ("Config mode" screen or silent, and the length of the session). The decision table is the one
 * of the spec (api/openapi.yaml, POST /api/system/config/session): every case where the spec says the screen is drawn
 * anyway is a line here. */
#include "config_session.h"

#include <stdio.h>
#include <string.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define BASE_MS     (60u * 60u * 1000u)
#define LOW_MS      (10u * 60u * 1000u)

static void test_parse(void)
{
    config_session_display_t d = CONFIG_SESSION_SILENT;
    CHECK(config_session_display_parse("screen", &d) && d == CONFIG_SESSION_SCREEN, "screen");
    CHECK(config_session_display_parse("silent", &d) && d == CONFIG_SESSION_SILENT, "silent");
    CHECK(config_session_display_parse("silent", NULL), "silent, no out");

    d = CONFIG_SESSION_SILENT;
    static const char *const bad[] = {
        "", " ", "Screen", "SCREEN", "Silent", "silent ", " silent", "screen\n", "silen", "silentt", "off", "on", "0", "1",
        "true", "null", "\"silent\"", "silent\0x" /* stops at the NUL: this is "silent" */,
    };
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
    {
        bool ok = config_session_display_parse(bad[i], &d);
        if (i == sizeof(bad) / sizeof(bad[0]) - 1)
            CHECK(ok, "an embedded NUL ends the C string");
        else
            CHECK(!ok, "'%s' is refused", bad[i]);
    }
    CHECK(!config_session_display_parse(NULL, &d), "NULL is refused");

    d = CONFIG_SESSION_SCREEN;
    config_session_display_parse("nope", &d);
    CHECK(d == CONFIG_SESSION_SCREEN, "a refused value leaves *out alone");
    d = CONFIG_SESSION_SILENT;
    config_session_display_parse("nope", &d);
    CHECK(d == CONFIG_SESSION_SILENT, "a refused value leaves *out alone (silent)");
}

static void test_str(void)
{
    CHECK(strcmp(config_session_display_str(CONFIG_SESSION_SCREEN), "screen") == 0, "str screen");
    CHECK(strcmp(config_session_display_str(CONFIG_SESSION_SILENT), "silent") == 0, "str silent");
    CHECK(strcmp(config_session_display_str((config_session_display_t)7), "screen") == 0, "unknown enum reads as screen");
    CHECK(CONFIG_SESSION_SCREEN == 0, "the default is zero");
}

static void test_from_stored(void)
{
    /* no key, unknown, damaged: screen */
    CHECK(config_session_display_from_stored(NULL) == CONFIG_SESSION_SCREEN, "no key");
    CHECK(config_session_display_from_stored("") == CONFIG_SESSION_SCREEN, "empty");
    CHECK(config_session_display_from_stored("loud") == CONFIG_SESSION_SCREEN, "a value of a later firmware");
    CHECK(config_session_display_from_stored("SILENT") == CONFIG_SESSION_SCREEN, "wrong case");
    CHECK(config_session_display_from_stored("sil\xff\xfe") == CONFIG_SESSION_SCREEN, "garbage bytes");
    CHECK(config_session_display_from_stored("screen") == CONFIG_SESSION_SCREEN, "screen");
    CHECK(config_session_display_from_stored("silent") == CONFIG_SESSION_SILENT, "silent");
    /* round trip */
    for (int d = CONFIG_SESSION_SCREEN; d <= CONFIG_SESSION_SILENT; d++)
        CHECK((int)config_session_display_from_stored(config_session_display_str((config_session_display_t)d)) == d, "round trip %d", d);
}

static config_session_ctx_t ctx(config_session_display_t setting)
{
    config_session_ctx_t c = {
        .setting = setting, .screen_built_in = true, .wifi_connected = true, .post_update = false,
        .battery_low = false, .base_ms = BASE_MS, .low_battery_ms = LOW_MS,
    };
    return c;
}

static void test_decide_normal(void)
{
    config_session_ctx_t c = ctx(CONFIG_SESSION_SCREEN);
    config_session_plan_t p = config_session_decide(&c);
    CHECK(p.draw_screen && !p.silent && p.timeout_ms == BASE_MS, "default: the screen, one hour");
    CHECK(p.reason != NULL, "a reason");

    c = ctx(CONFIG_SESSION_SILENT);
    p = config_session_decide(&c);
    CHECK(!p.draw_screen && p.silent && p.timeout_ms == BASE_MS, "silent, connected: widgets stay, one hour");
    CHECK(p.reason != NULL && strstr(p.reason, "silent") != NULL, "reason says silent");
}

static void test_decide_screen_anyway(void)
{
    /* the spec: the screen stays in the window after an OTA update ... */
    config_session_ctx_t c = ctx(CONFIG_SESSION_SILENT);
    c.post_update = true;
    config_session_plan_t p = config_session_decide(&c);
    CHECK(p.draw_screen && !p.silent && p.timeout_ms == BASE_MS, "post OTA: the screen, silent or not");

    /* ... and without Wi-Fi (the setup access point, or nothing) */
    c = ctx(CONFIG_SESSION_SILENT);
    c.wifi_connected = false;
    p = config_session_decide(&c);
    CHECK(p.draw_screen && !p.silent && p.timeout_ms == BASE_MS, "no Wi-Fi: the screen, silent or not");

    c.post_update = true;
    p = config_session_decide(&c);
    CHECK(p.draw_screen && !p.silent, "post OTA and no Wi-Fi");

    /* the same with the setting `screen`: nothing changes */
    c = ctx(CONFIG_SESSION_SCREEN);
    c.post_update = true;
    p = config_session_decide(&c);
    CHECK(p.draw_screen && !p.silent, "post OTA, screen");
    c = ctx(CONFIG_SESSION_SCREEN);
    c.wifi_connected = false;
    p = config_session_decide(&c);
    CHECK(p.draw_screen && !p.silent, "no Wi-Fi, screen");

    /* a low battery shortens only a silent session: these two keep their length */
    c = ctx(CONFIG_SESSION_SILENT);
    c.wifi_connected = false;
    c.battery_low = true;
    c.base_ms = 5u * 60u * 1000u;               /* the access point window */
    p = config_session_decide(&c);
    CHECK(p.draw_screen && p.timeout_ms == 5u * 60u * 1000u, "no Wi-Fi on a low battery: the window as it is");
    c = ctx(CONFIG_SESSION_SILENT);
    c.post_update = true;
    c.battery_low = true;
    c.base_ms = 5u * 60u * 1000u;
    p = config_session_decide(&c);
    CHECK(p.draw_screen && p.timeout_ms == 5u * 60u * 1000u, "post OTA on a low battery: the window as it is");
}

static void test_decide_battery(void)
{
    config_session_ctx_t c = ctx(CONFIG_SESSION_SILENT);
    c.battery_low = true;
    config_session_plan_t p = config_session_decide(&c);
    CHECK(!p.draw_screen && p.silent && p.timeout_ms == LOW_MS, "silent on a low battery: 10 minutes");
    CHECK(p.reason != NULL && strstr(p.reason, "battery") != NULL, "reason says battery");

    /* the setting `screen` is never shortened: the user sees the screen and that is the behaviour of before */
    c = ctx(CONFIG_SESSION_SCREEN);
    c.battery_low = true;
    p = config_session_decide(&c);
    CHECK(p.draw_screen && !p.silent && p.timeout_ms == BASE_MS, "screen on a low battery: one hour, as before 0.8.0");

    /* a base shorter than the low-battery length is never lengthened */
    c = ctx(CONFIG_SESSION_SILENT);
    c.battery_low = true;
    c.base_ms = 3u * 60u * 1000u;
    p = config_session_decide(&c);
    CHECK(p.silent && p.timeout_ms == 3u * 60u * 1000u, "never longer than the base");
    c.base_ms = LOW_MS;
    p = config_session_decide(&c);
    CHECK(p.silent && p.timeout_ms == LOW_MS, "equal");
}

static void test_decide_not_built_in(void)
{
    /* CONFIG_EKOS_SYSTEM_SCREEN_CONFIG off: no screen exists, so every connected session stays on the widgets */
    for (int s = CONFIG_SESSION_SCREEN; s <= CONFIG_SESSION_SILENT; s++)
    {
        config_session_ctx_t c = ctx((config_session_display_t)s);
        c.screen_built_in = false;
        config_session_plan_t p = config_session_decide(&c);
        CHECK(!p.draw_screen && p.silent && p.timeout_ms == BASE_MS, "no screen built in, setting %d: silent behaviour", s);
        CHECK(p.reason != NULL && strstr(p.reason, "not built in") != NULL, "reason says not built in");

        c.battery_low = true;
        p = config_session_decide(&c);
        CHECK(!p.draw_screen && p.silent && p.timeout_ms == LOW_MS, "no screen built in, low battery, setting %d", s);
    }
    /* never draw a screen that does not exist, whatever the case */
    for (int post = 0; post < 2; post++)
        for (int wifi = 0; wifi < 2; wifi++)
            for (int s = CONFIG_SESSION_SCREEN; s <= CONFIG_SESSION_SILENT; s++)
            {
                config_session_ctx_t c = ctx((config_session_display_t)s);
                c.screen_built_in = false;
                c.post_update = post;
                c.wifi_connected = wifi;
                CHECK(!config_session_decide(&c).draw_screen, "screen not built in: never drawn (post %d wifi %d)", post, wifi);
            }
}

static void test_decide_exhaustive(void)
{
    /* every combination: the screen is drawn exactly when it exists and the board is not silent; a silent plan is
     * connected and not after an OTA; the length is base or the low-battery length, never anything else */
    for (int bits = 0; bits < 64; bits++)
    {
        config_session_ctx_t c = {
            .setting = (bits & 1) ? CONFIG_SESSION_SILENT : CONFIG_SESSION_SCREEN,
            .screen_built_in = (bits & 2) != 0, .wifi_connected = (bits & 4) != 0, .post_update = (bits & 8) != 0,
            .battery_low = (bits & 16) != 0, .base_ms = (bits & 32) ? BASE_MS : 5u * 60u * 1000u, .low_battery_ms = LOW_MS,
        };
        config_session_plan_t p = config_session_decide(&c);
        CHECK(p.draw_screen == (c.screen_built_in && !p.silent), "bits %d: draw_screen", bits);
        if (p.silent)
            CHECK(c.wifi_connected && !c.post_update, "bits %d: a silent plan is connected and not post OTA", bits);
        CHECK(p.timeout_ms == c.base_ms || p.timeout_ms == LOW_MS, "bits %d: length", bits);
        CHECK(p.timeout_ms <= c.base_ms, "bits %d: never longer than the base", bits);
        CHECK(p.reason != NULL && p.reason[0] != '\0', "bits %d: reason", bits);
    }
}

static void test_corner(void)
{
    /* every combination: shown exactly when the session is silent, no system screen, no side bar */
    for (int bits = 0; bits < 8; bits++)
    {
        config_session_corner_ctx_t c = { .silent = (bits & 1) != 0, .system_screen = (bits & 2) != 0,
                                          .side_bar_on_screen = (bits & 4) != 0 };
        config_session_corner_plan_t p = config_session_corner_decide(&c);
        CHECK(p.show == (c.silent && !c.system_screen && !c.side_bar_on_screen), "corner bits %d: show", bits);
        CHECK(p.reason != NULL && p.reason[0] != '\0', "corner bits %d: reason", bits);
    }
    /* the three named cases, with their reason */
    config_session_corner_ctx_t silent_no_bar = { .silent = true };
    CHECK(config_session_corner_decide(&silent_no_bar).show, "silent without a bar: the corner gear");
    config_session_corner_ctx_t with_bar = { .silent = true, .side_bar_on_screen = true };
    CHECK(!config_session_corner_decide(&with_bar).show, "the bar has its own gear: one signal");
    config_session_corner_ctx_t with_screen = { .silent = true, .system_screen = true };
    CHECK(!config_session_corner_decide(&with_screen).show, "a system screen owns the display");
    config_session_corner_ctx_t not_silent = { 0 };
    CHECK(!config_session_corner_decide(&not_silent).show, "a session that draws Config mode has no corner gear");

    /* the two decisions together: a connected session whose setting is silent, or an image without the screen, shows
     * the corner gear when there is no bar; a session that draws the screen never does; no Wi-Fi never does */
    for (int bits = 0; bits < 32; bits++)
    {
        config_session_ctx_t c = {
            .setting = (bits & 1) ? CONFIG_SESSION_SILENT : CONFIG_SESSION_SCREEN,
            .screen_built_in = (bits & 2) != 0, .wifi_connected = (bits & 4) != 0, .post_update = (bits & 8) != 0,
            .battery_low = (bits & 16) != 0, .base_ms = BASE_MS, .low_battery_ms = LOW_MS,
        };
        config_session_plan_t plan = config_session_decide(&c);
        config_session_corner_ctx_t cc = { .silent = plan.silent };
        config_session_corner_plan_t cp = config_session_corner_decide(&cc);
        CHECK(cp.show == plan.silent, "bits %d: no bar, no system screen: the corner gear follows the plan", bits);
        if (cp.show)
            CHECK(!plan.draw_screen && c.wifi_connected && !c.post_update, "bits %d: shown only when Config mode is not drawn", bits);
    }
}

int main(void)
{
    test_parse();
    test_str();
    test_from_stored();
    test_decide_normal();
    test_decide_screen_anyway();
    test_decide_battery();
    test_decide_not_built_in();
    test_decide_exhaustive();
    test_corner();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
