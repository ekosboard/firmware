#ifndef BATTERY_ADC_H
#define BATTERY_ADC_H

#include "data_provider.h"

#define BATTERY_ADC_UNIT        ADC_UNIT_1
#define BATTERY_ADC_CHANNEL     ADC_CHANNEL_0       // GPIO1
#define BATTERY_ADC_ATTEN       ADC_ATTEN_DB_2_5    // Range 0–1.25V

// Voltage divider : 680kΩ / 150kΩ → ratio = 150 / (680 + 150)
#define BATTERY_DIVIDER_RATIO   (150.0f / (680.0f + 150.0f))   // ≈ 0.1807

// Readings per measurement (after one that is thrown away: the first conversion after a pause is unreliable
// behind 830 kΩ of source impedance): the BATTERY_ADC_TRIM lowest and highest are dropped, the rest averaged
#define BATTERY_ADC_SAMPLES     16
#define BATTERY_ADC_TRIM        4

// Cache TTL
#define BATTERY_CACHE_TTL_MS    (30 * 1000)   // 30 seconds

#ifdef __cplusplus
extern "C" {
#endif

    /**
     * @brief Return the battery ADC data provider instance.
     *        To be registered via provider_register() in provider_manager_init().
     *        Do not call directly from a widget - use provider_get("battery") instead.
     *
     * Exposed keys:
     *   "battery_pct"     (float)  Charge left, 0.0 – 100.0: the table of the cell of the board (battery_logic.c),
     *                              not a straight line between 3.0 V and 4.2 V
     *   "battery_voltage" (float)  Battery voltage in Volts (e.g. 3.85)
     *   "battery_mv"      (int)    The same in millivolts, never floored (3.0 V is not the bottom)
     *   "battery_usb"     (int)    1 when USB is plugged (PGOOD of the BQ24075), then the voltage is a live
     *                              reading of a cell on the charger
     * The voltage is the median of readings taken at rest (right after the wake-ups, see battery_monitor.h),
     * not a reading under the load of the Wi-Fi.
     *
     * Hardware:
     *   GPIO1 / ADC1_CH0
     *   Voltage divider: 680kΩ (series BAT+) / 150kΩ (to GND), ratio ≈ 0.1807
     *   LiPo 1S
     *
     * @return Pointer to the static data_provider_t for the battery.
     */
    data_provider_t *battery_adc_get_provider(void);

    /**
     * @brief One reading of the cell in millivolts: BATTERY_ADC_SAMPLES conversions, trimmed mean, calibrated,
     *        divider undone. No floor, no calibration offset (battery_monitor.c adds it). Not thread safe by
     *        itself: the monitor serialises the callers.
     * @return ESP_OK, ESP_ERR_INVALID_STATE if the ADC is not initialised, or the ADC error.
     */
    esp_err_t battery_adc_read_mv(int *mv_out);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* BATTERY_ADC_H */
