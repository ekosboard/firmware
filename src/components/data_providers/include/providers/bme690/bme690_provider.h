#ifndef BME690_PROVIDER_H
#define BME690_PROVIDER_H

#include "data_provider.h"

// Cache TTL
#define BME690_CACHE_TTL_MS    (30 * 1000)   // 30 seconds

#ifdef __cplusplus
extern "C" {
#endif

    /**
     * @brief Return the BME690 data provider instance.
     *        To be registered via provider_register() in provider_manager_init().
     *        Do not call directly from a widget — use provider_get("bme690") instead.
     *
     * Exposed keys:
     *   "temperature"    (float)  Temperature in degrees Celsius
     *   "humidity"       (float)  Relative humidity in percent (0.0 – 100.0)
     *   "pressure"       (float)  Atmospheric pressure in hPa
     *
     * No gas resistance: the heater stays off (no self-heating of the temperature reading, less power), and a
     * raw resistance is not an air quality figure (Bosch's index needs its closed BSEC library).
     *
     * Hardware:
     *   I2C address 0x76 (SDO to GND) or 0x77 (SDO to VDDIO): both are probed, the first that answers is used.
     *   Bus: SCL=GPIO14, SDA=GPIO21 (i2c_manager).
     *   Only a BME690 is accepted (variant id 0x02). A BME680 or BME688 at the same address is left to the
     *   bme680 provider: their formulas are not the same.
     *
     * Without a BME690 the provider is in PROVIDER_STATUS_ERROR_INIT: provider_get() still answers, with no value.
     *
     * @return Pointer to the static data_provider_t for the BME690.
     */
    data_provider_t *bme690_get_provider(void);

#ifdef __cplusplus
}
#endif

#endif /* BME690_PROVIDER_H */
