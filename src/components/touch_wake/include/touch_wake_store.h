#ifndef TOUCH_WAKE_STORE_H
#define TOUCH_WAKE_STORE_H

/* The touch wake-up setting in NVS: namespace "touch_wake" (its own, so that the "network and access" reset leaves it alone and the
 * factory reset erases it whole), key "cfg", one blob (touch_wake_blob_encode(): 3 + 5 x ranges bytes, 43 at most), written and
 * committed in one call: a power cut leaves the old setting or the new one, never half of a list. */

#include "esp_err.h"
#include "touch_wake.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Reads the setting. Nothing stored, a blob of another version, a damaged one or a read error all give the default (off, no range):
 * a board never refuses to start for this. ESP_OK when the value is the one stored or nothing was ever stored, ESP_ERR_INVALID_STATE
 * when what was stored could not be used (the default is returned), another code when NVS could not be read (the default again). */
esp_err_t touch_wake_store_load(touch_wake_cfg_t *cfg);

/* Writes the setting (ESP_ERR_INVALID_ARG when touch_wake_cfg_valid() is false: nothing is written). */
esp_err_t touch_wake_store_save(const touch_wake_cfg_t *cfg);

/* Back to the default: erases the namespace (the factory reset; idempotent). */
esp_err_t touch_wake_store_erase(void);

#ifdef __cplusplus
}
#endif

#endif /* TOUCH_WAKE_STORE_H */
