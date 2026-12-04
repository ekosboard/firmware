#include "providers/battery_adc.h"
#include "battery_logic.h"
#include "battery_monitor.h"
#include "data_provider.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"
#include <math.h>
#include <string.h>

static const char *TAG = "PROVIDER_BATTERY";

// ─────────────────────────────────────────────────────────────────────────────
//  Buffer de données en PSRAM (BSS — zero-init, pas d'initialiseurs)
// ─────────────────────────────────────────────────────────────────────────────

static EXT_RAM_BSS_ATTR provider_data_t s_battery_data;

// ─────────────────────────────────────────────────────────────────────────────
//  État interne du provider
// ─────────────────────────────────────────────────────────────────────────────

static adc_oneshot_unit_handle_t s_adc_handle  = NULL;
static adc_cali_handle_t         s_cali_handle = NULL;
static bool                      s_cali_ok     = false;

// ─────────────────────────────────────────────────────────────────────────────
//  Helpers
// ─────────────────────────────────────────────────────────────────────────────

/* Calibration init — tries curve fitting first, falls back to line fitting.
 * Both are chip-specific eFuse calibration schemes provided by ESP-IDF.
 * If neither is available (no eFuse data), raw conversion is used as fallback. */
static void calibration_init(void)
{
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id  = BATTERY_ADC_UNIT,
        .chan     = BATTERY_ADC_CHANNEL,
        .atten   = BATTERY_ADC_ATTEN,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    esp_err_t err = adc_cali_create_scheme_curve_fitting(&cali_cfg, &s_cali_handle);
    if (err == ESP_OK)
    {
        s_cali_ok = true;
        ESP_LOGI(TAG, "Calibration: curve fitting");
        return;
    }
#endif

#if ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
    adc_cali_line_fitting_config_t line_cfg = {
        .unit_id  = BATTERY_ADC_UNIT,
        .atten   = BATTERY_ADC_ATTEN,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    esp_err_t err = adc_cali_create_scheme_line_fitting(&line_cfg, &s_cali_handle);
    if (err == ESP_OK)
    {
        s_cali_ok = true;
        ESP_LOGI(TAG, "Calibration: line fitting");
        return;
    }
#endif

    ESP_LOGW(TAG, "No calibration scheme available — raw ADC conversion in use");
    s_cali_ok = false;
}

/* Raw fallback: linear mapping over the DB_2_5 range (0–1.25V).
 * Less accurate than eFuse calibration but avoids hardcoding 0.95V. */
static float raw_to_voltage_fallback(int32_t raw)
{
    /* DB_2_5 nominal full-scale: 1.25V */
    return (raw / 4095.0f) * 1.25f;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Provider functions
// ─────────────────────────────────────────────────────────────────────────────

static esp_err_t battery_init(void)
{
    adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = BATTERY_ADC_UNIT,
    };
    esp_err_t err = adc_oneshot_new_unit(&unit_cfg, &s_adc_handle);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "adc_oneshot_new_unit failed: %s", esp_err_to_name(err));
        return err;
    }

    adc_oneshot_chan_cfg_t chan_cfg = {
        .atten    = BATTERY_ADC_ATTEN,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    err = adc_oneshot_config_channel(s_adc_handle, BATTERY_ADC_CHANNEL, &chan_cfg);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "adc_oneshot_config_channel failed: %s", esp_err_to_name(err));
        adc_oneshot_del_unit(s_adc_handle);
        s_adc_handle = NULL;
        return err;
    }

    calibration_init();

    ESP_LOGI(TAG, "ADC init OK (unit=%d, ch=%d, atten=%d, cali=%s)",
             BATTERY_ADC_UNIT, BATTERY_ADC_CHANNEL, BATTERY_ADC_ATTEN,
             s_cali_ok ? "yes" : "no (fallback)");

    /* PGOOD pin, state machine, NVS marker. A failure there does not take the ADC down: the provider
     * still reads, only the tiers are off. */
    if (battery_monitor_init() != ESP_OK)
        ESP_LOGW(TAG, "battery monitor not started: no tiers");
    return ESP_OK;
}

esp_err_t battery_adc_read_mv(int *mv_out)
{
    if (s_adc_handle == NULL || mv_out == NULL)
        return ESP_ERR_INVALID_STATE;

    int raw_val = 0;

    /* The first conversion after a pause is unreliable behind 830 kΩ of source impedance */
    esp_err_t err = adc_oneshot_read(s_adc_handle, BATTERY_ADC_CHANNEL, &raw_val);
    if (err != ESP_OK)
        return err;

    int raws[BATTERY_ADC_SAMPLES];
    for (int i = 0; i < BATTERY_ADC_SAMPLES; i++)
    {
        err = adc_oneshot_read(s_adc_handle, BATTERY_ADC_CHANNEL, &raw_val);
        if (err != ESP_OK)
        {
            ESP_LOGE(TAG, "adc_oneshot_read failed: %s", esp_err_to_name(err));
            return err;
        }
        raws[i] = raw_val;
    }

    int raw = battery_logic_trimmed_mean(raws, BATTERY_ADC_SAMPLES, BATTERY_ADC_TRIM);

    /* raw -> millivolts on the ADC pin */
    float adc_mv;
    int mv = 0;
    if (s_cali_ok && adc_cali_raw_to_voltage(s_cali_handle, raw, &mv) == ESP_OK)
        adc_mv = (float)mv;
    else
        adc_mv = raw_to_voltage_fallback(raw) * 1000.0f;

    /* the divider undone: millivolts on the cell, not floored */
    *mv_out = (int)lroundf(adc_mv / BATTERY_DIVIDER_RATIO);
    ESP_LOGD(TAG, "raw=%d | adc=%.1f mV | cell=%d mV", raw, adc_mv, *mv_out);
    return ESP_OK;
}

static void put_float(provider_value_t *v, const char *key, float f)
{
    strncpy(v->key, key, PROVIDER_NAME_MAX_LEN - 1);
    v->key[PROVIDER_NAME_MAX_LEN - 1] = '\0';
    v->type  = PROVIDER_VAL_FLOAT;
    v->val.f = f;
}

static void put_int(provider_value_t *v, const char *key, int32_t i)
{
    strncpy(v->key, key, PROVIDER_NAME_MAX_LEN - 1);
    v->key[PROVIDER_NAME_MAX_LEN - 1] = '\0';
    v->type  = PROVIDER_VAL_INT;
    v->val.i = i;
}

/* The voltage is the median of the readings taken at rest at the wake-ups (battery_monitor.c), not a reading
 * under the load of the Wi-Fi: a reading taken while this runs (HTTP session, widget update) is 50 to 200 mV
 * too low. With USB plugged, or before the first rest reading, it is a live reading. */
static esp_err_t battery_read(provider_data_t *out)
{
    if (s_adc_handle == NULL)
    {
        out->status = PROVIDER_STATUS_ERROR_INIT;
        out->count  = 0;
        return ESP_FAIL;
    }

    battery_status_t st;
    esp_err_t err = battery_monitor_get(&st);
    if (err != ESP_OK)
    {
        out->status = PROVIDER_STATUS_ERROR_READ;
        out->count  = 0;
        return err;
    }

    ESP_LOGD(TAG, "mv=%d | pct=%.1f%% | usb=%d | rest=%d | tier=%s",
             st.mv, st.pct, st.usb, st.from_rest, battery_tier_str(st.tier));

    out->count  = 4;
    out->status = PROVIDER_STATUS_OK;
    put_float(&out->values[0], "battery_pct",     st.pct);
    put_float(&out->values[1], "battery_voltage", st.mv / 1000.0f);
    put_int(&out->values[2],   "battery_mv",      st.mv);
    put_int(&out->values[3],   "battery_usb",     st.usb ? 1 : 0);
    return ESP_OK;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Struct de définition du provider — en DRAM interne (pas EXT_RAM_BSS_ATTR)
//
//  EXT_RAM_BSS_ATTR zero-initialise la section au boot, ce qui écraserait
//  tous les initialiseurs statiques (.name, .init, .read...) et laisserait
//  les pointeurs à NULL → crash dans strlen() au premier log.
//
//  Règle : EXT_RAM_BSS_ATTR uniquement pour les buffers sans initialiseurs
//  (ex: s_battery_data ci-dessus). Les structs avec pointeurs/valeurs
//  restent en DRAM interne (section .data).
// ─────────────────────────────────────────────────────────────────────────────

static data_provider_t s_battery_provider = {
    .name           = "battery",
    .state          = PROVIDER_STATUS_UNAVAILABLE,
    .cache_ttl_ms   = BATTERY_CACHE_TTL_MS,
    .last_read_ms   = 0,
    .cached_data    = &s_battery_data,
    .init           = battery_init,
    .read           = battery_read,
    .on_data        = NULL,
};

// ─────────────────────────────────────────────────────────────────────────────
//  Public entry point
// ─────────────────────────────────────────────────────────────────────────────

data_provider_t *battery_adc_get_provider(void)
{
    return &s_battery_provider;
}
