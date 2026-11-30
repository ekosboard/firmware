#include "ota_validation.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "OTA_VALIDATION";
static TaskHandle_t s_task;             /* NULL when nothing is pending */
static SemaphoreHandle_t s_lock;        /* serialises the marking */
static volatile bool s_healthy;
static bool s_booted_pending;           /* the running image was PENDING_VERIFY at boot */
static volatile bool s_done;
static volatile int64_t s_healthy_us;     /* esp_timer time of the healthy point */

static float uptime_s(void)
{
    return (float)(esp_timer_get_time() / 1000) / 1000.0f;
}

static const char *state_name(esp_ota_img_states_t state)
{
    switch (state)
    {
        case ESP_OTA_IMG_NEW:               return "NEW";
        case ESP_OTA_IMG_PENDING_VERIFY:    return "PENDING_VERIFY";
        case ESP_OTA_IMG_VALID:             return "VALID";
        case ESP_OTA_IMG_INVALID:           return "INVALID";
        case ESP_OTA_IMG_ABORTED:           return "ABORTED";
        case ESP_OTA_IMG_UNDEFINED:         return "UNDEFINED";
        default:                            return "?";
    }
}

/* Marks the running image valid, once. */
static void mark_valid_once(const char *why)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (!s_done)
    {
        esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
        if (err == ESP_OK)
        {
            s_done = true;
            ESP_LOGI(TAG, "image marked valid (%s), rollback cancelled, uptime %.1f s", why, uptime_s());
        }
        else
        {
            ESP_LOGE(TAG, "esp_ota_mark_app_valid_cancel_rollback failed: %s", esp_err_to_name(err));
        }
    }
    xSemaphoreGive(s_lock);
}

static void validation_task(void *arg)
{
    if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(OTA_VALIDATION_BOOT_TIMEOUT_MS)) == 0)
    {
        ESP_LOGE(TAG, "healthy point not reached within %d s: rolling back to the previous image",
                 OTA_VALIDATION_BOOT_TIMEOUT_MS / 1000);
        esp_err_t err = esp_ota_mark_app_invalid_rollback_and_reboot();
        /* Only reached if the rollback is not possible. */
        ESP_LOGE(TAG, "rollback failed (%s): plain restart", esp_err_to_name(err));
        esp_restart();
    }

    ESP_LOGI(TAG, "healthy point reached, validating the image in %d s", OTA_VALIDATION_STABLE_MS / 1000);
    vTaskDelay(pdMS_TO_TICKS(OTA_VALIDATION_STABLE_MS));
    mark_valid_once("stable");

    vTaskDelete(NULL);
}

void ota_validation_init(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;

    s_lock = xSemaphoreCreateMutex();
    if (running == NULL || esp_ota_get_state_partition(running, &state) != ESP_OK)
    {
        ESP_LOGI(TAG, "running image has no OTA state: nothing to validate");
        return;
    }

    ESP_LOGI(TAG, "running image: %s, state %s", running->label, state_name(state));
    if (state != ESP_OTA_IMG_PENDING_VERIFY)
        return;
    s_booted_pending = true;

    if (xTaskCreate(validation_task, "ota_validation", 3072, NULL, 2, &s_task) != pdPASS)
    {
        /* Without the task the image would stay pending: roll back on the next reset. */
        s_task = NULL;
        ESP_LOGE(TAG, "cannot create the validation task");
    }
}

bool ota_validation_booted_pending(void)
{
    return s_booted_pending;
}

void ota_validation_healthy(void)
{
    if (s_healthy)
        return;
    s_healthy_us = esp_timer_get_time();
    s_healthy = true;

    /* Always logged, pending image or not: this is the real duration of the boot (LittleFS mount
     * or format, hardware, LVGL, first frame), to be compared with the guard. */
    ESP_LOGI(TAG, "healthy point reached %.1f s after boot (rollback guard: %d s)%s", uptime_s(),
             OTA_VALIDATION_BOOT_TIMEOUT_MS / 1000, s_task ? "" : ", no validation pending");
    if (s_task != NULL)
        xTaskNotifyGive(s_task);
}

void ota_validation_validate_now(const char *reason, uint32_t min_stable_ms)
{
    if (s_task == NULL || !s_healthy || s_done)
        return;

    uint32_t stable_ms = (uint32_t)((esp_timer_get_time() - s_healthy_us) / 1000);
    if (stable_ms < min_stable_ms)
    {
        ESP_LOGI(TAG, "not validating (%s): only %u ms since the healthy point, %u ms wanted",
                 reason ? reason : "now", (unsigned)stable_ms, (unsigned)min_stable_ms);
        return;
    }

    mark_valid_once(reason ? reason : "now");
}
