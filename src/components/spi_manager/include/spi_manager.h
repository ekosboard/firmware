#ifndef SPI_MANAGER_H
#define SPI_MANAGER_H

#include <stdbool.h>
#include "driver/spi_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

    /* Initialize a SPI bus if not already initialized. Idempotent: calling this
     * function multiple times with the same host returns ESP_OK without
     * re-initializing the bus. Thread-safe. */
    /* @Parameters:
     *   host     - SPI host to initialize (SPI2_HOST or SPI3_HOST on ESP32-S3,
     *              SPI1_HOST is reserved for flash/PSRAM and must not be used)
     *   bus_cfg  - Bus configuration (MOSI/MISO/SCLK pins, max_transfer_sz)
     *   dma_chan - DMA channel, SPI_DMA_CH_AUTO is recommended
     */
    /* @Return: ESP_OK on success or if the bus was already initialized,
     *          ESP_ERR_INVALID_ARG if host is out of range, propagates
     *          spi_bus_initialize() errors otherwise */
    esp_err_t spi_manager_init_bus(spi_host_device_t host,
            const spi_bus_config_t *bus_cfg,
            spi_dma_chan_t dma_chan);

    /* Add a device to a previously initialized bus. The driver handles CS,
     * clock speed and mode per-device, and arbitrates transactions between
     * devices sharing the same bus automatically. */
    /* @Parameters:
     *   host       - SPI host the device is attached to
     *   dev_cfg    - Device configuration (CS pin, clock speed, mode, queue_size)
     *   out_handle - Output device handle, used for transactions and removal
     */
    /* @Return: ESP_OK on success, ESP_ERR_INVALID_STATE if the bus was not
     *          initialized first, propagates spi_bus_add_device() errors
     *          otherwise */
    esp_err_t spi_manager_add_device(spi_host_device_t host,
            const spi_device_interface_config_t *dev_cfg,
            spi_device_handle_t *out_handle);

    /* Remove a device previously added with spi_manager_add_device(). */
    /* @Parameters:
     *   handle - Device handle returned by spi_manager_add_device()
     */
    /* @Return: ESP_OK on success, propagates spi_bus_remove_device() errors
     *          otherwise */
    esp_err_t spi_manager_remove_device(spi_device_handle_t handle);

    /* Check whether a given SPI host has already been initialized. */
    /* @Parameters:
     *   host - SPI host to check
     */
    /* @Return: true if initialized, false otherwise or if host is out of range */
    bool spi_manager_bus_is_initialized(spi_host_device_t host);

#ifdef __cplusplus
}
#endif

#endif
