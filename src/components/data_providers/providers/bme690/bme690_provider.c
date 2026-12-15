#include "bme690_provider.h"
#include "bme69x.h"
#include "bme69x_defs.h"
#include "data_provider.h"
#include "i2c_manager.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static const char *TAG = "PROVIDER_BME690";

// ─────────────────────────────────────────────────────────────────────────────
//  Buffer de données en PSRAM (BSS — zero-init, pas d'initialiseurs)
// ─────────────────────────────────────────────────────────────────────────────

static EXT_RAM_BSS_ATTR provider_data_t s_bme690_data;

// ─────────────────────────────────────────────────────────────────────────────
//  État interne du provider
// ─────────────────────────────────────────────────────────────────────────────

static struct bme69x_dev        s_dev;
static struct bme69x_conf       s_conf;
static i2c_master_dev_handle_t  s_i2c_dev = NULL;

// Gas channel: one forced measurement heats the plate (CONFIG_PROVIDER_BME690_HEATR_TEMP_C for
// CONFIG_PROVIDER_BME690_HEATR_DUR_MS, 320 C and 2 s by default). 150 ms, the setting of the Bosch examples, is
// too short for one reading every 5 min: the sensor is cold at each reading and sits at the floor of its
// converter. The gas resistance is a raw value in ohms, not an air quality index: the widget turns it into a
// RELATIVE level (components/widgets/widget_utils/air_quality.c). The heater runs only during a reading.
#define BME690_HEATR_TEMP_C     CONFIG_PROVIDER_BME690_HEATR_TEMP_C
#define BME690_HEATR_DUR_MS     CONFIG_PROVIDER_BME690_HEATR_DUR_MS
/* One number that names the heater profile, given with every reading so that a consumer can tell when the scale of
 * the gas resistance changed (float: exact up to 2^24, 400 * 10000 + 4000 fits). */
#define BME690_GAS_PROFILE_ID   ((float)(BME690_HEATR_TEMP_C * 10000 + BME690_HEATR_DUR_MS))

// Plausible readings. Anything outside is a bus or formula problem, never shown as a measure.
#define BME690_T_MIN_C      (-40.0f)
#define BME690_T_MAX_C      (85.0f)
#define BME690_H_MIN_PCT    (0.0f)
#define BME690_H_MAX_PCT    (100.5f)
#define BME690_P_MIN_HPA    (300.0f)
#define BME690_P_MAX_HPA    (1100.0f)

// ─────────────────────────────────────────────────────────────────────────────
//  Callbacks Bosch → i2c_manager
// ─────────────────────────────────────────────────────────────────────────────

static BME69X_INTF_RET_TYPE bme690_i2c_read(uint8_t reg_addr, uint8_t *reg_data, uint32_t len, void *intf_ptr)
{
    i2c_master_dev_handle_t dev = (i2c_master_dev_handle_t)intf_ptr;
    esp_err_t err = i2c_manager_write_read(dev, &reg_addr, 1, reg_data, len);
    return (err == ESP_OK) ? BME69X_INTF_RET_SUCCESS : BME69X_E_COM_FAIL;
}

static BME69X_INTF_RET_TYPE bme690_i2c_write(uint8_t reg_addr, const uint8_t *reg_data, uint32_t len, void *intf_ptr)
{
    i2c_master_dev_handle_t dev = (i2c_master_dev_handle_t)intf_ptr;

    /* The driver writes at most a few registers at a time; refuse anything larger than the buffer. */
    uint8_t buf[1 + 32];
    if (len > sizeof(buf) - 1)
        return BME69X_E_COM_FAIL;
    buf[0] = reg_addr;
    memcpy(&buf[1], reg_data, len);

    esp_err_t err = i2c_manager_write(dev, buf, len + 1);
    return (err == ESP_OK) ? BME69X_INTF_RET_SUCCESS : BME69X_E_COM_FAIL;
}

static void bme690_delay_us(uint32_t period, void *intf_ptr)
{
    (void)intf_ptr;
    if (period >= 2000)
        vTaskDelay(pdMS_TO_TICKS((period + 999) / 1000));   /* the tick is 1 ms: do not hold the CPU */
    else
        esp_rom_delay_us(period);
}

// ─────────────────────────────────────────────────────────────────────────────
//  Detection
// ─────────────────────────────────────────────────────────────────────────────

/* Tries one address. ESP_OK: a BME690 answers, s_i2c_dev and s_dev are ready. ESP_ERR_NOT_FOUND: nothing answers.
 * ESP_ERR_NOT_SUPPORTED: a chip answers, which is not a BME690 (its handle is released). */
static esp_err_t try_address(i2c_master_bus_handle_t bus, uint8_t address)
{
    if (i2c_master_probe(bus, address, 50) != ESP_OK)
        return ESP_ERR_NOT_FOUND;

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = address,
        .scl_speed_hz    = 100000,
    };
    i2c_master_dev_handle_t handle = NULL;
    esp_err_t err = i2c_master_bus_add_device(bus, &dev_cfg, &handle);
    if (err != ESP_OK)
    {
        ESP_LOGW(TAG, "0x%02x answers but i2c_master_bus_add_device failed: %s", address, esp_err_to_name(err));
        return ESP_ERR_NOT_FOUND;
    }

    memset(&s_dev, 0, sizeof(s_dev));
    s_dev.intf     = BME69X_I2C_INTF;
    s_dev.intf_ptr = (void *)handle;
    s_dev.read     = bme690_i2c_read;
    s_dev.write    = bme690_i2c_write;
    s_dev.delay_us = bme690_delay_us;
    s_dev.amb_temp = 25;

    /* bme69x_init() begins with a soft reset. Read the chip id first: a BME280 (0x60) on the same address must not be
     * reset, it would lose its oversampling (pressure and humidity then read as if the measure was skipped). */
    uint8_t chip_id = 0;
    if (s_dev.read(BME69X_REG_CHIP_ID, &chip_id, 1, s_dev.intf_ptr) != BME69X_INTF_RET_SUCCESS || chip_id != BME69X_CHIP_ID)
    {
        ESP_LOGW(TAG, "0x%02x answers, it is not a BME690 (chip id 0x%02x), left untouched", address, chip_id);
        i2c_master_bus_rm_device(handle);
        return ESP_ERR_NOT_SUPPORTED;
    }
    /* A BME680 or a BME688 has the same chip id; its variant id (0x00 or 0x01) is a register that does not need a reset
     * to be read. Leave it untouched too: the bme680 provider, when it is built, has configured it. Any other value, or a
     * failed read, goes on as before (a BME690 answers 0x02). */
    uint8_t variant_id = BME690_VARIANT_GAS_HIGH;
    if (s_dev.read(BME69X_REG_VARIANT_ID, &variant_id, 1, s_dev.intf_ptr) == BME69X_INTF_RET_SUCCESS &&
        (variant_id == 0x00 || variant_id == 0x01))
    {
        ESP_LOGW(TAG, "0x%02x answers, it is a BME680/BME688 (variant id 0x%02x), left untouched", address, variant_id);
        i2c_master_bus_rm_device(handle);
        return ESP_ERR_NOT_SUPPORTED;
    }

    int8_t rslt = bme69x_init(&s_dev);
    if (rslt != BME69X_OK || s_dev.variant_id != BME690_VARIANT_GAS_HIGH)
    {
        ESP_LOGW(TAG, "0x%02x answers, it is not a BME690 (init %d, chip id 0x%02x, variant id 0x%02x)",
                address, rslt, s_dev.chip_id, (unsigned)s_dev.variant_id);
        i2c_master_bus_rm_device(handle);
        return ESP_ERR_NOT_SUPPORTED;
    }

    s_i2c_dev = handle;
    ESP_LOGI(TAG, "BME690 found at 0x%02x (chip id 0x%02x, variant id 0x%02x)",
            address, s_dev.chip_id, (unsigned)s_dev.variant_id);
    return ESP_OK;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Provider functions
// ─────────────────────────────────────────────────────────────────────────────

static esp_err_t bme690_provider_init(void)
{
    i2c_master_bus_handle_t bus = i2c_manager_get_bus();
    if (bus == NULL)
    {
        ESP_LOGW(TAG, "I2C bus not initialized");
        return ESP_ERR_INVALID_STATE;
    }

    const uint8_t addresses[] = { BME69X_I2C_ADDR_LOW, BME69X_I2C_ADDR_HIGH };
    esp_err_t found = ESP_ERR_NOT_FOUND;
    for (size_t i = 0; i < sizeof(addresses) && found != ESP_OK; i++)
        found = try_address(bus, addresses[i]) == ESP_OK ? ESP_OK : found;

    if (found != ESP_OK)
    {
        ESP_LOGW(TAG, "no BME690 on the I2C bus (0x%02x, 0x%02x): the provider stays without data",
                BME69X_I2C_ADDR_LOW, BME69X_I2C_ADDR_HIGH);
        return ESP_ERR_NOT_FOUND;
    }

    // oversampling x2 / x4 / x2, no filter, forced mode, heater on for the gas channel
    s_conf.os_hum  = BME69X_OS_2X;
    s_conf.os_temp = BME69X_OS_2X;
    s_conf.os_pres = BME69X_OS_4X;
    s_conf.filter  = BME69X_FILTER_OFF;
    s_conf.odr     = BME69X_ODR_NONE;
    int8_t rslt = bme69x_set_conf(&s_conf, &s_dev);
    if (rslt != BME69X_OK)
    {
        ESP_LOGE(TAG, "bme69x_set_conf failed (rslt=%d)", rslt);
        return ESP_FAIL;
    }

    struct bme69x_heatr_conf heatr_conf = {
        .enable     = BME69X_ENABLE,
        .heatr_temp = BME690_HEATR_TEMP_C,
        .heatr_dur  = BME690_HEATR_DUR_MS,
    };
    rslt = bme69x_set_heatr_conf(BME69X_FORCED_MODE, &heatr_conf, &s_dev);
    if (rslt != BME69X_OK)
    {
        ESP_LOGE(TAG, "bme69x_set_heatr_conf failed (rslt=%d)", rslt);
        return ESP_FAIL;
    }

    return ESP_OK;
}

static void set_float(provider_value_t *value, const char *key, float number)
{
    strncpy(value->key, key, PROVIDER_NAME_MAX_LEN - 1);
    value->key[PROVIDER_NAME_MAX_LEN - 1] = '\0';
    value->type  = PROVIDER_VAL_FLOAT;
    value->val.f = number;
}

static esp_err_t bme690_provider_read(provider_data_t *out)
{
    if (s_i2c_dev == NULL)
    {
        out->status = PROVIDER_STATUS_ERROR_INIT;
        out->count  = 0;
        return ESP_FAIL;
    }

    int8_t rslt = bme69x_set_op_mode(BME69X_FORCED_MODE, &s_dev);
    if (rslt != BME69X_OK)
    {
        ESP_LOGE(TAG, "bme69x_set_op_mode failed (rslt=%d)", rslt);
        out->status = PROVIDER_STATUS_ERROR_READ;
        out->count  = 0;
        return ESP_FAIL;
    }

    // End of the measurement: duration computed by the Bosch API, plus the heater time
    s_dev.delay_us(bme69x_get_meas_dur(BME69X_FORCED_MODE, &s_conf, &s_dev) + BME690_HEATR_DUR_MS * 1000u, s_dev.intf_ptr);

    struct bme69x_data data;
    uint8_t n_data = 0;
    rslt = bme69x_get_data(BME69X_FORCED_MODE, &data, &n_data, &s_dev);
    if (rslt != BME69X_OK || n_data == 0)
    {
        ESP_LOGE(TAG, "bme69x_get_data failed (rslt=%d, n=%d)", rslt, n_data);
        out->status = PROVIDER_STATUS_ERROR_READ;
        out->count  = 0;
        return ESP_FAIL;
    }

    if (!(data.status & BME69X_NEW_DATA_MSK))
    {
        ESP_LOGW(TAG, "No new data available");
        out->status = PROVIDER_STATUS_STALE;
        out->count  = 0;
        return ESP_FAIL;
    }

    float pressure_hpa = data.pressure / 100.0f;      // FPU build: Pa
    if (data.temperature < BME690_T_MIN_C || data.temperature > BME690_T_MAX_C ||
            data.humidity < BME690_H_MIN_PCT || data.humidity > BME690_H_MAX_PCT ||
            pressure_hpa < BME690_P_MIN_HPA || pressure_hpa > BME690_P_MAX_HPA)
    {
        ESP_LOGE(TAG, "implausible reading (%.1f C, %.1f %%, %.1f hPa): not used",
                data.temperature, data.humidity, pressure_hpa);
        out->status = PROVIDER_STATUS_ERROR_READ;
        out->count  = 0;
        return ESP_FAIL;
    }

    // Gas: valid only when the measurement finished, the heater reached its temperature and the converter is not at
    // its end stop. 0 otherwise. Seen on the BME690 of the desk board (2026-12-04, heater 320 C / 150 ms): ADC 1023
    // with range 13 at every reading, i.e. 5685 ohm whatever the air: that is not a measurement.
    uint8_t raw[2] = { 0, 0 };
    bool saturated = (bme69x_get_regs(BME69X_REG_FIELD0 + 15, raw, 2, &s_dev) != BME69X_OK) ||
                     ((((unsigned)raw[0] << 2) | (raw[1] >> 6)) >= 1023);
    bool gas_valid = (data.status & BME69X_GASM_VALID_MSK) && (data.status & BME69X_HEAT_STAB_MSK) && !saturated;
    static bool s_saturation_logged;
    if (saturated && !s_saturation_logged)
    {
        ESP_LOGW(TAG, "gas ADC at its end stop (raw 0x%02x 0x%02x): not a measurement, no gas value is given", raw[0], raw[1]);
        s_saturation_logged = true;
    }

    ESP_LOGD(TAG, "temp=%.2f C | hum=%.2f %% | press=%.2f hPa | gas=%.0f Ohm (valid=%d)",
            data.temperature, data.humidity, pressure_hpa, data.gas_resistance, gas_valid);

    out->status = PROVIDER_STATUS_OK;
    out->count  = 5;
    set_float(&out->values[0], "temperature", data.temperature);
    set_float(&out->values[1], "humidity",    data.humidity);
    set_float(&out->values[2], "pressure",    pressure_hpa);
    set_float(&out->values[3], "gas_resistance", gas_valid ? data.gas_resistance : 0.0f);
    set_float(&out->values[4], "gas_profile", BME690_GAS_PROFILE_ID);
    return ESP_OK;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Struct de définition du provider — en DRAM interne (pas EXT_RAM_BSS_ATTR)
// ─────────────────────────────────────────────────────────────────────────────

static data_provider_t s_bme690_provider = {
    .name           = "bme690",
    .state          = PROVIDER_STATUS_UNAVAILABLE,
    .cache_ttl_ms   = BME690_CACHE_TTL_MS,
    .last_read_ms   = 0,
    .cached_data    = &s_bme690_data,
    .init           = bme690_provider_init,
    .read           = bme690_provider_read,
    .on_data        = NULL,
};

data_provider_t *bme690_get_provider(void)
{
    return &s_bme690_provider;
}
