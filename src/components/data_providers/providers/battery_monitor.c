#include "battery_monitor.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "providers/battery_adc.h"
#include "sdkconfig.h"

#include <string.h>

static const char *TAG = "BATTERY";

/* A reading outside this range is not a cell (no battery on the sense line, a floating pin, a broken jumper):
 * it is ignored, never a tier. A LiPo with its protection cannot be read below about 2.5 V by a running board. */
#define BATTERY_VALID_MIN_MV    2000
#define BATTERY_VALID_MAX_MV    4600

/* "Never" for the update manager: TIMER_MASK of widget.h, the largest delay it carries (bit 31 is WIFI_REQUIRED) */
#define BATTERY_NEVER_MS        0x7FFFFFFFu

/* Pause between the readings of the start (nothing else runs, the cell is at rest) */
#define BOOT_READING_GAP_MS     150

/* NVS: one byte, "the empty screen is on the e-paper"; one byte, "the power was cut for an empty cell" */
#define NVS_NAMESPACE           "battery"
#define NVS_KEY_EMPTY           "empty"
#define NVS_KEY_CUT             "cut"

static battery_cfg_t        s_cfg;
static battery_state_t      s_state;
static battery_cut_cfg_t    s_cut_cfg;
static battery_cut_state_t  s_cut;
static bool                 s_booted_after_cut;
static SemaphoreHandle_t    s_mutex;
static bool                 s_ready;

static int                  s_median_mv;
static bool                 s_has_median;
static battery_panel_t      s_panel = BATTERY_PANEL_NONE;   /* what our screens show on the e-paper */
static bool                 s_marker_empty;                 /* the same, for EMPTY, in NVS */

/* ------------------------------------------------------------------------------------------ helpers */

const char *battery_tier_str(battery_tier_t tier)
{
    switch (tier)
    {
        case BATTERY_TIER_NORMAL:   return "normal";
        case BATTERY_TIER_ECO:      return "eco";
        case BATTERY_TIER_LOW:      return "low";
        case BATTERY_TIER_EMPTY:    return "empty";
        default:                    return "?";
    }
}

static uint32_t now_s(void)
{
    /* esp_timer keeps counting through the light sleeps (the FreeRTOS tick does not) */
    return (uint32_t)(esp_timer_get_time() / 1000000ULL);
}

static void make_cfg(battery_cfg_t *c)
{
    c->eco_mv        = CONFIG_BATTERY_ECO_MV;
    c->low_mv        = CONFIG_BATTERY_LOW_MV;
    c->empty_mv      = CONFIG_BATTERY_EMPTY_MV;
    c->hyst_mv       = CONFIG_BATTERY_HYST_MV;
    c->confirm_n     = CONFIG_BATTERY_CONFIRM_N;
    c->window        = CONFIG_BATTERY_MEDIAN_SAMPLES;
    c->spacing_s     = CONFIG_BATTERY_SAMPLE_SPACING_S;
    c->valid_min_mv  = BATTERY_VALID_MIN_MV;
    c->valid_max_mv  = BATTERY_VALID_MAX_MV;

    if (c->window < c->confirm_n)
        c->window = c->confirm_n;       /* N readings must fit in the ring */
}

/* PGOOD of the BQ24075: open drain, low = input power good = USB plugged. Three reads half a millisecond apart,
 * two low or more is USB (a pad that settles after a wake-up does not decide on one read). */
static bool read_usb(void)
{
#if CONFIG_BATTERY_PGOOD_ENABLE
    int lows = 0;
    for (int i = 0; i < 3; i++)
    {
        if (gpio_get_level((gpio_num_t)CONFIG_BATTERY_PGOOD_GPIO) == 0)
            lows++;
        if (i < 2)
            esp_rom_delay_us(500);
    }
    return lows >= 2;
#else
    return false;
#endif
}

/* One reading of the cell. The caller holds the mutex (the ADC is shared with the provider). */
static bool read_cell_mv(int *mv)
{
    int raw_mv = 0;
    if (battery_adc_read_mv(&raw_mv) != ESP_OK)
        return false;
    *mv = raw_mv + CONFIG_BATTERY_CAL_OFFSET_MV;
    return true;
}

static bool lock(void)
{
    return s_mutex != NULL && xSemaphoreTake(s_mutex, pdMS_TO_TICKS(2000)) == pdTRUE;
}

static void unlock(void)
{
    xSemaphoreGive(s_mutex);
}

static bool marker_load_key(const char *key)
{
    nvs_handle_t h;
    uint8_t v = 0;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK)
        return false;
    nvs_get_u8(h, key, &v);
    nvs_close(h);
    return v != 0;
}

static bool marker_store_key(const char *key, bool on)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK)
    {
        ESP_LOGW(TAG, "marker %s: nvs_open failed", key);
        return false;
    }
    bool ok = nvs_set_u8(h, key, on ? 1 : 0) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    if (!ok)
        ESP_LOGW(TAG, "marker %s: write failed", key);
    return ok;
}

static bool marker_load(void)           { return marker_load_key(NVS_KEY_EMPTY); }
static void marker_store(bool on)       { marker_store_key(NVS_KEY_EMPTY, on); }

static void make_cut_cfg(battery_cut_cfg_t *c)
{
    c->cut_mv     = CONFIG_BATTERY_CUT_MV;
    c->confirm_n  = CONFIG_BATTERY_CUT_CONFIRM_N;
    c->spacing_s  = CONFIG_BATTERY_CUT_SPACING_S;
}

/* One rest reading for the cut count. The caller holds the mutex. ok: a reading was taken. */
static bool cut_feed(uint32_t t, int mv, bool ok, bool usb)
{
    battery_cut_obs_t o = {
        .now_s              = t,
        .mv                 = mv,
        .plausible          = ok && battery_logic_mv_plausible(&s_cfg, mv),
        .usb                = usb,
        .tier               = s_state.tier,
        .empty_screen_shown = (s_panel == BATTERY_PANEL_EMPTY),
    };
    bool due = battery_cut_feed(&s_cut, &s_cut_cfg, &o);
    if (due || s_cut.count > 0)
        ESP_LOGI(TAG, "cut: %d/%d readings under %d mV%s", s_cut.count, s_cut_cfg.confirm_n, s_cut_cfg.cut_mv,
                 due ? " -> DUE" : "");
    return due;
}

/* ------------------------------------------------------------------------------------------ public */

esp_err_t battery_monitor_init(void)
{
    if (s_ready)
        return ESP_OK;

    make_cfg(&s_cfg);
    if (!battery_logic_cfg_valid(&s_cfg))
    {
        ESP_LOGE(TAG, "thresholds eco %d > low %d > empty %d / N %d / median %d are not valid: built-in values used",
                 s_cfg.eco_mv, s_cfg.low_mv, s_cfg.empty_mv, s_cfg.confirm_n, s_cfg.window);
        s_cfg.eco_mv = 3600; s_cfg.low_mv = 3450; s_cfg.empty_mv = 3300;
        s_cfg.hyst_mv = 100; s_cfg.confirm_n = 3; s_cfg.window = 5; s_cfg.spacing_s = 60;
    }

    make_cut_cfg(&s_cut_cfg);
    if (!battery_cut_cfg_valid(&s_cut_cfg, &s_cfg))
    {
        ESP_LOGE(TAG, "cut: threshold %d mV / N %d are not valid (above the empty threshold %d mV?): built-in values used",
                 s_cut_cfg.cut_mv, s_cut_cfg.confirm_n, s_cfg.empty_mv);
        s_cut_cfg.cut_mv = s_cfg.empty_mv; s_cut_cfg.confirm_n = 3; s_cut_cfg.spacing_s = 240;
    }
    battery_cut_init(&s_cut);

    s_mutex = xSemaphoreCreateMutex();
    if (s_mutex == NULL)
        return ESP_ERR_NO_MEM;

    battery_state_init(&s_state);
    s_has_median = false;

#if CONFIG_BATTERY_PGOOD_ENABLE
    /* PGOOD is open drain and has no external pull-up on the board: the internal one is the pull-up */
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << CONFIG_BATTERY_PGOOD_GPIO,
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&io);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "PGOOD gpio_config(GPIO%d) failed: %s", CONFIG_BATTERY_PGOOD_GPIO, esp_err_to_name(err));
        return err;
    }
#endif

    /* Written by battery_cut before it pulled GPIO42: the power went away on purpose. Read once, then cleared (the
     * board is up again, so USB came back). */
    s_booted_after_cut = marker_load_key(NVS_KEY_CUT);
    if (s_booted_after_cut)
    {
        ESP_LOGW(TAG, "this start follows a power cut for an empty cell (marker \"cut\" in NVS): cleared");
        marker_store_key(NVS_KEY_CUT, false);
    }

    s_marker_empty = marker_load();
    s_panel = s_marker_empty ? BATTERY_PANEL_EMPTY : BATTERY_PANEL_NONE;
    s_ready = true;

    ESP_LOGI(TAG, "monitor ready: eco %d mV, low %d mV, empty %d mV, hysteresis %d mV, N=%d, median of %d, "
             "spacing %d s, offset %d mV, empty marker %d",
             s_cfg.eco_mv, s_cfg.low_mv, s_cfg.empty_mv, s_cfg.hyst_mv, s_cfg.confirm_n, s_cfg.window,
             (int)s_cfg.spacing_s, CONFIG_BATTERY_CAL_OFFSET_MV, s_marker_empty);
#if CONFIG_BATTERY_PGOOD_ENABLE
    ESP_LOGI(TAG, "PGOOD on GPIO%d (internal pull-up, low = USB): reads %s now",
             CONFIG_BATTERY_PGOOD_GPIO, read_usb() ? "USB plugged" : "no USB");
#else
    ESP_LOGW(TAG, "PGOOD disabled (BATTERY_PGOOD_ENABLE=n): USB is assumed absent");
#endif
    return ESP_OK;
}

battery_wake_t battery_monitor_wake(void)
{
    battery_wake_t w;
    memset(&w, 0, sizeof(w));
    if (!s_ready)
        return w;

    bool usb = read_usb();
    int mv = 0;

    if (!lock())
        return w;

    bool ok = read_cell_mv(&mv);
    if (!ok && !usb)
    {
        /* Nothing was read and no USB: no information, no decision (the tier stays) */
        w.tier = battery_state_effective_tier(&s_state);
        w.prev_tier = w.tier;
        w.panel_act = BATTERY_PANEL_ACT_NONE;
        w.stay_down = battery_logic_stay_down(w.tier, false);
        unlock();
        ESP_LOGW(TAG, "wake: ADC read failed, tier unchanged (%s)", battery_tier_str(w.tier));
        return w;
    }

    uint32_t t_s = now_s();
    battery_update_t u = battery_state_feed(&s_state, &s_cfg, t_s, ok ? mv : 0, usb);
    s_has_median = u.has_median;
    s_median_mv  = u.has_median ? u.median_mv : 0;

    battery_tier_t eff = battery_state_effective_tier(&s_state);
    w.cut_due = cut_feed(t_s, mv, ok, usb);
    battery_panel_t wanted = battery_logic_panel_wanted(eff, usb);

    w.valid      = ok;
    w.mv         = mv;
    w.median_mv  = s_median_mv;
    w.pct        = battery_logic_mv_to_pct(s_has_median ? s_median_mv : mv);
    w.usb        = usb;
    w.tier       = eff;
    w.prev_tier  = u.prev_tier;
    w.changed    = u.changed;
    w.panel_act  = battery_logic_panel_action(s_panel, wanted);
    w.stay_down  = battery_logic_stay_down(eff, usb);
    int held     = s_state.count;
    unlock();

    ESP_LOGI(TAG, "wake reading: %d mV%s, median %d mV (%.1f%%), %d reading(s), USB %s, tier %s%s%s%s",
             mv, u.accepted ? "" : " (same wake-up or ignored: not counted)", w.median_mv, (double)w.pct, held,
             usb ? "plugged" : "no", battery_tier_str(eff),
             u.changed ? " (was " : "", u.changed ? battery_tier_str(u.prev_tier) : "", u.changed ? ")" : "");
    return w;
}

battery_boot_info_t battery_monitor_boot(void)
{
    battery_boot_info_t b;
    memset(&b, 0, sizeof(b));
    if (!s_ready)
        return b;

    int mvs[BATTERY_WINDOW_MAX];
    int got = 0;
    bool usb = read_usb();

    for (int i = 0; i < s_cfg.confirm_n; i++)
    {
        int mv;
        if (lock())
        {
            bool ok = read_cell_mv(&mv);
            unlock();
            if (ok)
                mvs[got++] = mv;
        }
        if (i + 1 < s_cfg.confirm_n)
            vTaskDelay(pdMS_TO_TICKS(BOOT_READING_GAP_MS));
    }

    b.usb = usb;
    b.panel_is_empty = s_marker_empty;
    if (got == 0)
    {
        ESP_LOGW(TAG, "boot: no reading, starting as usual");
        return b;
    }

    int tmp[BATTERY_WINDOW_MAX];
    memcpy(tmp, mvs, (size_t)got * sizeof(int));
    b.mv = battery_logic_median(tmp, got);

    battery_boot_t verdict = battery_logic_boot_decide(&s_cfg, mvs, got, usb, s_marker_empty);
    b.stay_down = (verdict == BATTERY_BOOT_STAY_DOWN);

    if (lock())
    {
        /* The median of the start is a rest reading (nothing runs yet): it seeds the state machine */
        battery_update_t u = battery_state_feed(&s_state, &s_cfg, now_s(), b.mv, usb);
        if (b.stay_down)
            s_state.tier = BATTERY_TIER_EMPTY;
        s_has_median = u.has_median;
        s_median_mv  = u.has_median ? u.median_mv : 0;
        b.cut_due = cut_feed(now_s(), b.mv, true, usb);
        unlock();
    }

    if (!b.stay_down && s_marker_empty)
    {
        /* The start goes on and draws: the empty screen will not be on the e-paper any more */
        battery_monitor_panel_shown(BATTERY_PANEL_NONE);
        b.panel_is_empty = false;
    }

    ESP_LOGI(TAG, "boot: %d reading(s), median %d mV (%.1f%%), USB %s, empty marker %d -> %s",
             got, b.mv, (double)battery_logic_mv_to_pct(b.mv), usb ? "plugged" : "no", s_marker_empty,
             b.stay_down ? "STAY DOWN (no Wi-Fi)" : "go on");
    return b;
}

void battery_monitor_panel_shown(battery_panel_t panel)
{
    if (!s_ready)
        return;
    if (!lock())
        return;
    s_panel = panel;
    bool want_marker = (panel == BATTERY_PANEL_EMPTY);
    bool changed = (want_marker != s_marker_empty);
    s_marker_empty = want_marker;
    unlock();

    if (changed)
        marker_store(want_marker);
}

esp_err_t battery_monitor_get(battery_status_t *out)
{
    if (!s_ready || out == NULL)
        return ESP_ERR_INVALID_STATE;

    bool usb = read_usb();

    if (!lock())
        return ESP_ERR_TIMEOUT;

    int mv = 0;
    bool from_rest = false;
    if (!usb && s_has_median)
    {
        mv = s_median_mv;
        from_rest = true;
    }
    else if (!read_cell_mv(&mv))
    {
        unlock();
        return ESP_FAIL;
    }

    out->mv        = mv;
    out->pct       = battery_logic_mv_to_pct(mv);
    out->usb       = usb;
    out->from_rest = from_rest;
    out->tier      = usb ? BATTERY_TIER_NORMAL : s_state.tier;
    unlock();
    return ESP_OK;
}

battery_tier_t battery_monitor_tier(void)
{
    if (!s_ready || !lock())
        return BATTERY_TIER_NORMAL;
    battery_tier_t t = battery_state_effective_tier(&s_state);
    unlock();
    return t;
}

bool battery_ok_for_ota(void)
{
    if (!s_ready)
        return true;

    bool usb = read_usb();
    if (!lock())
        return true;
    battery_tier_t t = s_state.tier;
    unlock();

    bool ok = battery_logic_ok_for_ota(t, usb);
    if (!ok)
        ESP_LOGW(TAG, "OTA refused: tier %s, no USB", battery_tier_str(t));
    return ok;
}

uint32_t battery_eco_stretch_ms(uint32_t delay_ms)
{
    battery_tier_t t = battery_monitor_tier();
    return battery_logic_eco_delay(t, delay_ms, CONFIG_BATTERY_ECO_FACTOR,
                                   (uint32_t)CONFIG_BATTERY_ECO_MAX_EXTRA_MIN * 60u * 1000u, BATTERY_NEVER_MS);
}

uint32_t battery_empty_sleep_ms(void)
{
    return (uint32_t)CONFIG_BATTERY_EMPTY_SLEEP_MIN * 60u * 1000u;
}

/* ------------------------------------------------------------------------------------------ power cut */

bool battery_monitor_usb_now(void)
{
    return read_usb();
}

bool battery_monitor_booted_after_cut(void)
{
    return s_booted_after_cut;
}

bool battery_monitor_cut_marker(bool on)
{
    if (!marker_store_key(NVS_KEY_CUT, on))
        return false;
    return marker_load_key(NVS_KEY_CUT) == on;
}

esp_err_t battery_monitor_cut_pull(void)
{
#if CONFIG_BATTERY_CUT_ENABLE
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << CONFIG_BATTERY_CUT_GPIO,
        .mode         = GPIO_MODE_OUTPUT,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    /* The level first, then the direction: the pin goes from "floating, held low by R25" to "driven high" */
    esp_err_t err = gpio_set_level((gpio_num_t)CONFIG_BATTERY_CUT_GPIO, 1);
    if (err != ESP_OK)
        return err;
    err = gpio_config(&io);
    if (err != ESP_OK)
        return err;
    return gpio_set_level((gpio_num_t)CONFIG_BATTERY_CUT_GPIO, 1);
#else
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

void battery_monitor_cut_release(void)
{
#if CONFIG_BATTERY_CUT_ENABLE
    gpio_set_level((gpio_num_t)CONFIG_BATTERY_CUT_GPIO, 0);
#endif
}
