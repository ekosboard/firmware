/* Host test of touch_wake_store.c against a memory NVS: what is stored, what comes back, a damaged or foreign blob, failures at
 * each step, the namespace and the key. No ESP-IDF. */
#include "touch_wake_store.h"
#include "nvs.h"
#include "esp_log.h"

#include <stdio.h>
#include <string.h>

int shim_log_warnings;

/* ---------------------------------------------------------------------------------------------------------- memory NVS */
static struct {
    char    ns[16];
    char    key[16];
    uint8_t value[96];
    size_t  len;
    int     present;
    int     committed;      /* what a power cut would keep: set by commit */
    uint8_t cvalue[96];
    size_t  clen;
    int     cpresent;
} nvs;
static int fail_open, fail_set, fail_commit, fail_get, fail_erase, opens_rw;

esp_err_t nvs_open(const char *ns, nvs_open_mode_t mode, nvs_handle_t *h)
{
    if (fail_open) return ESP_FAIL;
    if (mode == NVS_READONLY && !(nvs.cpresent || nvs.present || nvs.ns[0]) && strcmp(ns, nvs.ns) != 0 && nvs.ns[0] == 0)
        return ESP_ERR_NVS_NOT_FOUND;
    if (mode == NVS_READWRITE) { opens_rw++; strncpy(nvs.ns, ns, sizeof(nvs.ns) - 1); }
    else if (strcmp(ns, nvs.ns) != 0) return ESP_ERR_NVS_NOT_FOUND;
    *h = 1;
    return ESP_OK;
}
void nvs_close(nvs_handle_t h) { (void)h; }
esp_err_t nvs_get_blob(nvs_handle_t h, const char *key, void *out, size_t *len)
{
    (void)h;
    if (fail_get) return ESP_FAIL;
    if (!nvs.present || strcmp(key, nvs.key) != 0) return ESP_ERR_NVS_NOT_FOUND;
    if (*len < nvs.len) { *len = nvs.len; return ESP_ERR_NVS_INVALID_LENGTH; }
    memcpy(out, nvs.value, nvs.len);
    *len = nvs.len;
    return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t h, const char *key, const void *value, size_t len)
{
    (void)h;
    if (fail_set) return ESP_ERR_NVS_NOT_ENOUGH_SPACE;
    strncpy(nvs.key, key, sizeof(nvs.key) - 1);
    memcpy(nvs.value, value, len);
    nvs.len = len;
    nvs.present = 1;
    return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t h)
{
    (void)h;
    if (fail_commit) return ESP_FAIL;
    memcpy(nvs.cvalue, nvs.value, sizeof(nvs.value));
    nvs.clen = nvs.len;
    nvs.cpresent = nvs.present;
    nvs.committed++;
    return ESP_OK;
}
esp_err_t nvs_erase_all(nvs_handle_t h)
{
    (void)h;
    if (fail_erase) return ESP_FAIL;
    nvs.present = 0;
    nvs.len = 0;
    return ESP_OK;
}

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("  FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void reset_nvs(void)
{
    memset(&nvs, 0, sizeof(nvs));
    fail_open = fail_set = fail_commit = fail_get = fail_erase = 0;
    opens_rw = 0;
    shim_log_warnings = 0;
}

static void put_raw(const uint8_t *b, size_t n)
{
    memset(&nvs, 0, sizeof(nvs));
    strcpy(nvs.ns, "touch_wake");
    strcpy(nvs.key, "cfg");
    memcpy(nvs.value, b, n);
    nvs.len = n;
    nvs.present = 1;
}

int main(void)
{
    touch_wake_cfg_t c, back;

    /* nothing stored */
    reset_nvs();
    memset(&back, 0x55, sizeof(back));
    CHECK(touch_wake_store_load(&back) == ESP_OK && !back.enabled && back.count == 0, "nothing stored: the default");
    CHECK(shim_log_warnings == 0, "nothing stored is not a warning");
    CHECK(touch_wake_store_load(NULL) == ESP_ERR_INVALID_ARG, "NULL");

    /* save, then load */
    touch_wake_cfg_default(&c);
    c.enabled = true;
    c.count = 2;
    c.ranges[0] = (touch_wake_range_t){ 360, 480, 0x1F };
    c.ranges[1] = (touch_wake_range_t){ 1320, 120, 0 };
    CHECK(touch_wake_store_save(&c) == ESP_OK, "save");
    CHECK(strcmp(nvs.ns, "touch_wake") == 0 && strcmp(nvs.key, "cfg") == 0, "namespace touch_wake, key cfg (%s/%s)", nvs.ns, nvs.key);
    CHECK(nvs.committed == 1 && nvs.clen == 13, "one commit, 13 bytes (%d, %zu)", nvs.committed, nvs.clen);
    memset(&back, 0x55, sizeof(back));
    CHECK(touch_wake_store_load(&back) == ESP_OK && back.enabled && back.count == 2 && back.ranges[0].days == 0x1F && back.ranges[1].start == 1320 && back.ranges[1].end == 120, "load gives what was saved");

    /* the default (off, nothing) is saved as is and read back */
    touch_wake_cfg_default(&c);
    CHECK(touch_wake_store_save(&c) == ESP_OK && touch_wake_store_load(&back) == ESP_OK && !back.enabled && back.count == 0, "off, no range, round trip");

    /* an invalid setting is never written */
    reset_nvs();
    touch_wake_cfg_default(&c);
    c.enabled = true;
    CHECK(touch_wake_store_save(&c) == ESP_ERR_INVALID_ARG && opens_rw == 0 && !nvs.present, "on with no range is refused before NVS");
    c.count = 1;
    c.ranges[0] = (touch_wake_range_t){ 100, 100, 0 };
    CHECK(touch_wake_store_save(&c) == ESP_ERR_INVALID_ARG && opens_rw == 0, "start == end is refused");
    CHECK(touch_wake_store_save(NULL) == ESP_ERR_INVALID_ARG, "NULL");

    /* NVS failures on save */
    reset_nvs();
    c.ranges[0] = (touch_wake_range_t){ 100, 200, 0 };
    fail_open = 1;
    CHECK(touch_wake_store_save(&c) == ESP_FAIL, "open fails");
    fail_open = 0; fail_set = 1;
    CHECK(touch_wake_store_save(&c) != ESP_OK, "set fails");
    fail_set = 0; fail_commit = 1;
    CHECK(touch_wake_store_save(&c) == ESP_FAIL, "commit fails");
    CHECK(!nvs.cpresent, "nothing was committed");
    fail_commit = 0;

    /* a failed save leaves the old value: set fails after a good save */
    reset_nvs();
    touch_wake_cfg_t old = c;
    old.enabled = true;
    CHECK(touch_wake_store_save(&old) == ESP_OK, "first save");
    touch_wake_cfg_t newer = old;
    newer.ranges[0].end = 300;
    fail_commit = 1;
    CHECK(touch_wake_store_save(&newer) != ESP_OK, "second save fails at the commit");
    fail_commit = 0;
    /* what a power cut keeps is the committed copy */
    uint8_t keep[96]; size_t keep_len = nvs.clen;
    memcpy(keep, nvs.cvalue, keep_len);
    put_raw(keep, keep_len);
    CHECK(touch_wake_store_load(&back) == ESP_OK && back.ranges[0].end == 200, "the old setting is what a power cut leaves");

    /* load failures */
    reset_nvs();
    CHECK(touch_wake_store_save(&old) == ESP_OK, "save");
    fail_get = 1;
    memset(&back, 0x55, sizeof(back));
    CHECK(touch_wake_store_load(&back) == ESP_FAIL && !back.enabled && back.count == 0, "read error: error and the default");
    fail_get = 0;
    fail_open = 1;
    memset(&back, 0x55, sizeof(back));
    CHECK(touch_wake_store_load(&back) == ESP_FAIL && !back.enabled && back.count == 0, "open error: error and the default");
    fail_open = 0;

    /* foreign or damaged blobs: ESP_ERR_INVALID_STATE, the default, a warning */
    static const struct { uint8_t b[60]; size_t n; const char *what; } bad[] = {
        { { 2, 1, 1, 0x68, 0x01, 0xE0, 0x01, 0x11 }, 8, "version 2" },
        { { 0, 1, 1, 0x68, 0x01, 0xE0, 0x01, 0x11 }, 8, "version 0" },
        { { 1, 1, 1, 0x68, 0x01, 0xE0, 0x01 }, 7, "cut" },
        { { 1, 1, 1, 0x68, 0x01, 0xE0, 0x01, 0x11, 0x00 }, 9, "one byte too long" },
        { { 1, 1, 0 }, 3, "on with no range" },
        { { 1, 5, 1, 0x68, 0x01, 0xE0, 0x01, 0x11 }, 8, "enabled = 5" },
        { { 1, 1, 1, 0x68, 0x01, 0x68, 0x01, 0x11 }, 8, "start == end" },
        { { 1, 1, 1, 0xA0, 0x05, 0xE0, 0x01, 0x11 }, 8, "start 1440" },
        { { 1, 1, 1, 0x68, 0x01, 0xE1, 0x05, 0x11 }, 8, "end 1505" },
        { { 1, 1, 1, 0x68, 0x01, 0xE0, 0x01, 0x91 }, 8, "a day above sunday" },
        { { 1, 0, 9 }, 3, "9 ranges" },
        { { 0 }, 0, "empty" },
        { { 0xff, 0xff, 0xff, 0xff }, 4, "garbage" },
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
    {
        put_raw(bad[i].b, bad[i].n);
        shim_log_warnings = 0;
        memset(&back, 0x55, sizeof(back));
        esp_err_t e = touch_wake_store_load(&back);
        CHECK(e == ESP_ERR_INVALID_STATE, "%s: error %d", bad[i].what, e);
        CHECK(!back.enabled && back.count == 0, "%s: the default", bad[i].what);
        CHECK(shim_log_warnings == 1, "%s: one warning (%d)", bad[i].what, shim_log_warnings);
    }
    /* a blob longer than any valid one */
    {
        uint8_t big[80];
        memset(big, 1, sizeof(big));
        put_raw(big, sizeof(big));
        shim_log_warnings = 0;
        CHECK(touch_wake_store_load(&back) == ESP_ERR_INVALID_STATE && !back.enabled && shim_log_warnings == 1, "80 bytes: refused, no overflow");
    }
    /* a valid blob under another key or namespace is not ours */
    put_raw((const uint8_t[]){ 1, 1, 1, 0x68, 0x01, 0xE0, 0x01, 0x11 }, 8);
    strcpy(nvs.key, "other");
    CHECK(touch_wake_store_load(&back) == ESP_OK && !back.enabled, "another key: nothing stored");
    put_raw((const uint8_t[]){ 1, 1, 1, 0x68, 0x01, 0xE0, 0x01, 0x11 }, 8);
    strcpy(nvs.ns, "time_fmt");
    CHECK(touch_wake_store_load(&back) == ESP_OK && !back.enabled, "another namespace: nothing stored");

    /* erase */
    reset_nvs();
    CHECK(touch_wake_store_save(&old) == ESP_OK, "save");
    CHECK(touch_wake_store_erase() == ESP_OK, "erase");
    CHECK(touch_wake_store_load(&back) == ESP_OK && !back.enabled && back.count == 0, "after the erase: the default");
    CHECK(touch_wake_store_erase() == ESP_OK, "erase again");
    fail_erase = 1;
    CHECK(touch_wake_store_erase() == ESP_FAIL, "erase fails");
    fail_erase = 0; fail_open = 1;
    CHECK(touch_wake_store_erase() == ESP_FAIL, "erase: open fails");
    fail_open = 0; fail_commit = 1;
    CHECK(touch_wake_store_erase() == ESP_FAIL, "erase: commit fails");

    printf("touch_wake_store: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
