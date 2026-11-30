#ifndef OTA_VALIDATION_H
#define OTA_VALIDATION_H

/* Validation of a freshly updated image (bootloader rollback).
 *
 * With CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE the bootloader starts the first boot of an
 * image written by OTA in the PENDING_VERIFY state. Any reset before the image is marked
 * valid (crash, watchdog, power cut) makes the next boot fall back to the previous slot.
 *
 * ota_validation_init() is called first thing in app_main(). If the running image is
 * PENDING_VERIFY it starts a small task that:
 *   - waits for ota_validation_healthy(); if that does not come within
 *     OTA_VALIDATION_BOOT_TIMEOUT_MS (boot stuck, no reset to trigger the rollback) it marks
 *     the image invalid and reboots, which boots the previous slot;
 *   - then lets the firmware run for OTA_VALIDATION_STABLE_MS, so that a crash shortly after
 *     the healthy point still rolls back, and finally marks the image valid.
 * For any other state (factory-flashed image, already valid) it does nothing.
 *
 * Anything that resets the board or cuts its power on purpose (a reboot asked by the user, deep
 * sleep, power cut by GPIO, battery protection) must call ota_validation_validate_now() first:
 * after the healthy point the image is then validated at once instead of staying pending, which
 * would send the next power-up back to the old image. Today that is POST /api/system/config/reboot;
 * there is no deep sleep nor GPIO power cut in the firmware yet.
 *
 * The light sleep of the power manager is not a reset, but it freezes the FreeRTOS ticks that time
 * the stability window: the window could then end hours later, at the first wake-up, and a power
 * loss during the sleep (empty battery, cable pulled) would roll back a healthy image. The power
 * manager therefore calls it with OTA_VALIDATION_MIN_STABLE_BEFORE_SLEEP_MS, so that a crash
 * shortly after the healthy point is still caught by the window.
 *
 * The 120 s guard and the 20 s window are timed in FreeRTOS ticks, which do not advance during a
 * light sleep. The power manager only sleeps once INIT_SETUP_UI has called
 * ota_validation_healthy(), so a boot that is stuck before the healthy point is covered; a boot
 * that went to sleep before it would not be (the next reset would still roll it back).
 *
 * While the image is pending, esp_ota_begin() refuses a new update
 * (ESP_ERR_OTA_ROLLBACK_INVALID_STATE): POST /api/system/ota/start answers an error for
 * about the first half minute after an update. */

#include <stdint.h>

#define OTA_VALIDATION_BOOT_TIMEOUT_MS  (120 * 1000)
#define OTA_VALIDATION_STABLE_MS        (20 * 1000)
#define OTA_VALIDATION_MIN_STABLE_BEFORE_SLEEP_MS   (10 * 1000)

#ifdef __cplusplus
extern "C" {
#endif

    void        ota_validation_init(void);
    /* True when the image that is running was PENDING_VERIFY when it booted, that is, an OTA update
     * has just been installed. Stays true until the next reset, even once the image is validated. */
    bool        ota_validation_booted_pending(void);
    /* Call once the system is up: NVS and LittleFS mounted, LVGL running, first frame sent.
     * Must not depend on Wi-Fi or on the HTTP server. Logs the boot duration; starts the validation
     * only if the image is pending. */
    void        ota_validation_healthy(void);
    /* If the healthy point was reached at least min_stable_ms ago, validates the image now (without
     * waiting for the rest of the stability window). Otherwise, or when nothing is pending, it does
     * nothing. Safe to call from any task, any number of times. */
    void        ota_validation_validate_now(const char *reason, uint32_t min_stable_ms);

#ifdef __cplusplus
}
#endif
#endif
