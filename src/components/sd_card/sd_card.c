#include "sd_card.h"
#include "driver/spi_common.h"
#include "spi_manager.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "driver/sdspi_host.h"
#include "esp_bit_defs.h"

static const char *TAG = "sd_card";

static sdmmc_card_t     *s_card = NULL;
static sd_card_status_t  s_status = SD_CARD_STATUS_UNMOUNTED;
static SemaphoreHandle_t s_mutex = NULL;

static void ensure_mutex(void)
{
    if (s_mutex == NULL)
    {
        s_mutex = xSemaphoreCreateMutex();
    }
}

esp_err_t sd_card_mount(void)
{
    ensure_mutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);

    if (s_status == SD_CARD_STATUS_MOUNTED)
    {
        ESP_LOGW(TAG, "SD card already mounted");
        xSemaphoreGive(s_mutex);
        return ESP_OK;
    }

    if (!spi_manager_bus_is_initialized(SPI3_HOST)) {
        ESP_LOGE(TAG, "Extension SPI bus not initialized, call setup_spi_bus() first");
        s_status = SD_CARD_STATUS_ERROR;
        xSemaphoreGive(s_mutex);
        return ESP_ERR_INVALID_STATE;
    }

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI3_HOST;

    sdspi_device_config_t slot_cfg = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_cfg.gpio_cs = CONFIG_SD_CARD_GPIO_CS;
    slot_cfg.host_id = SPI3_HOST;

    esp_vfs_fat_mount_config_t mount_cfg = {
#ifdef CONFIG_SD_CARD_FORMAT_IF_MOUNT_FAILED
        .format_if_mount_failed = true,
#else
        .format_if_mount_failed = false,
#endif
        .max_files              = CONFIG_SD_CARD_MAX_FILES,
        .allocation_unit_size   = CONFIG_SD_CARD_ALLOCATION_UNIT_SIZE,
    };

    esp_err_t err = esp_vfs_fat_sdspi_mount(CONFIG_SD_CARD_MOUNT_POINT, &host, &slot_cfg,
            &mount_cfg, &s_card);

    if (err != ESP_OK)
    {
        if (err == ESP_FAIL)
        {
            ESP_LOGE(TAG, "Mount failed, card may need formatting");
        }
        else
        {
            ESP_LOGE(TAG, "SD card init failed: %s", esp_err_to_name(err));
        }
        s_status = SD_CARD_STATUS_ERROR;
        s_card = NULL;
        xSemaphoreGive(s_mutex);
        return err;
    }

    s_status = SD_CARD_STATUS_MOUNTED;
    ESP_LOGI(TAG, "SD card mounted at %s", CONFIG_SD_CARD_MOUNT_POINT);

    xSemaphoreGive(s_mutex);
    return ESP_OK;
}

esp_err_t sd_card_unmount(void)
{
    ensure_mutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);

    if (s_status != SD_CARD_STATUS_MOUNTED)
    {
        xSemaphoreGive(s_mutex);
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = esp_vfs_fat_sdcard_unmount(CONFIG_SD_CARD_MOUNT_POINT, s_card);
    if (err == ESP_OK)
    {
        s_card = NULL;
        s_status = SD_CARD_STATUS_UNMOUNTED;
        ESP_LOGI(TAG, "SD card unmounted");
    }
    else
    {
        ESP_LOGE(TAG, "Unmount failed: %s", esp_err_to_name(err));
    }

    xSemaphoreGive(s_mutex);
    return err;
}

sd_card_status_t sd_card_get_status(void)
{
    ensure_mutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    sd_card_status_t status = s_status;
    xSemaphoreGive(s_mutex);
    return status;
}

esp_err_t sd_card_get_info(sd_card_info_t *out_info)
{
    if (out_info == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    ensure_mutex();
    xSemaphoreTake(s_mutex, portMAX_DELAY);

    if (s_status != SD_CARD_STATUS_MOUNTED || s_card == NULL)
    {
        xSemaphoreGive(s_mutex);
        return ESP_ERR_INVALID_STATE;
    }

    memset(out_info, 0, sizeof(sd_card_info_t));

    /* cid.name is not guaranteed null-terminated within its own bounds */
    size_t copy_len = sizeof(s_card->cid.name) < sizeof(out_info->name) - 1
        ? sizeof(s_card->cid.name)
        : sizeof(out_info->name) - 1;
    memcpy(out_info->name, s_card->cid.name, copy_len);
    out_info->name[copy_len] = '\0';

    uint64_t total_bytes = 0, free_bytes = 0;
    esp_err_t err = esp_vfs_fat_info(CONFIG_SD_CARD_MOUNT_POINT, &total_bytes, &free_bytes);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_vfs_fat_info failed: %s", esp_err_to_name(err));
        xSemaphoreGive(s_mutex);
        return err;
    }

    out_info->capacity_bytes = total_bytes;
    out_info->free_bytes     = free_bytes;

    xSemaphoreGive(s_mutex);
    return ESP_OK;
}
