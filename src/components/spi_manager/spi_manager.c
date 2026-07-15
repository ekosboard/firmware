#include "spi_manager.h"
#include <string.h>
#include "driver/spi_common.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "hal/spi_types.h"

static const char *TAG = "spi_manager";

/* SPI1_HOST is reserved (flash/PSRAM) but kept in the array for direct
 * indexing by spi_host_device_t without offset arithmetic. */
#define SPI_MANAGER_HOST_COUNT (SPI3_HOST + 1)

static bool s_bus_initialized[SPI_MANAGER_HOST_COUNT] = { false };
static SemaphoreHandle_t s_state_mutex = NULL;

/* Lazily create the state mutex on first use. Safe under concurrent callers
 * since FreeRTOS scheduler guarantees atomicity for the pointer check only
 * up to the point of creation; in this codebase spi_manager is expected to
 * be initialized from a single setup task before other tasks touch it. */
static void ensure_mutex(void)
{
    if (s_state_mutex == NULL)
    {
        s_state_mutex = xSemaphoreCreateMutex();
    }
}

esp_err_t spi_manager_init_bus(spi_host_device_t host, const spi_bus_config_t *bus_cfg, spi_dma_chan_t dma_chan)
{
    if (host < 0 || host >= SPI_MANAGER_HOST_COUNT || bus_cfg == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    ensure_mutex();
    xSemaphoreTake(s_state_mutex, portMAX_DELAY);

    if (s_bus_initialized[host])
    {
        ESP_LOGD(TAG, "SPI host %d already initialized, skipping", host);
        xSemaphoreGive(s_state_mutex);
        return ESP_OK;
    }

    esp_err_t err = spi_bus_initialize(host, bus_cfg, dma_chan);
    if (err == ESP_OK)
    {
        s_bus_initialized[host] = true;
        ESP_LOGI(TAG, "SPI host %d initialized", host + 1);
    }
    else
    {
        ESP_LOGE(TAG, "Failed to initialize SPI host %d: %s", host, esp_err_to_name(err));
    }

    xSemaphoreGive(s_state_mutex);
    return err;
}

esp_err_t spi_manager_add_device(spi_host_device_t host, const spi_device_interface_config_t *dev_cfg, spi_device_handle_t *out_handle)
{
    if (host < 0 || host >= SPI_MANAGER_HOST_COUNT || dev_cfg == NULL || out_handle == NULL) 
    {
        return ESP_ERR_INVALID_ARG;
    }

    ensure_mutex();
    xSemaphoreTake(s_state_mutex, portMAX_DELAY);

    if (!s_bus_initialized[host])
    {
        ESP_LOGE(TAG, "Cannot add device: SPI host %d not initialized", host);
        xSemaphoreGive(s_state_mutex);
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = spi_bus_add_device(host, dev_cfg, out_handle);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Failed to add device on SPI host %d: %s", host, esp_err_to_name(err));
    }

    xSemaphoreGive(s_state_mutex);
    return err;
}

esp_err_t spi_manager_remove_device(spi_device_handle_t handle)
{
    if (handle == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = spi_bus_remove_device(handle);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Failed to remove device: %s", esp_err_to_name(err));
    }

    return err;
}

bool spi_manager_bus_is_initialized(spi_host_device_t host)
{
    if (host < 0 || host >= SPI_MANAGER_HOST_COUNT)
    {
        return false;
    }

    ensure_mutex();
    xSemaphoreTake(s_state_mutex, portMAX_DELAY);
    bool initialized = s_bus_initialized[host];
    xSemaphoreGive(s_state_mutex);

    return initialized;
}
