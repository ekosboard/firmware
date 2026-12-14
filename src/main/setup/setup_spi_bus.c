#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_err.h"
#include "esp_log.h"
#include "spi_manager.h"

static const char *TAG = "SETUP_SPI_BUS";

esp_err_t setup_spi_bus(void)
{
    /* SPI2 (EPD) reste géré directement par le driver EPD pour l'instant,
     * migration prévue dans une session dédiée */

    /* spi_bus_config_t spi2_cfg = { */
    /*     .mosi_io_num = CONFIG_INT_SPI_BUS_MOSI_GPIO, */
    /*     .miso_io_num = CONFIG_INT_SPI_BUS_MISO_GPIO, */
    /*     .sclk_io_num = CONFIG_INT_SPI_BUS_SCLK_GPIO, */
    /*     .quadwp_io_num = -1, */
    /*     .quadhd_io_num = -1, */
    /*     .max_transfer_sz = 4096, */
    /* }; */

    /* esp_err_t err = spi_manager_init_bus(SPI2_HOST, &spi2_cfg, SDSPI_DEFAULT_DMA); */
    /* if (err != ESP_OK) */
    /* { */
    /*     ESP_LOGE(TAG, "Failed to init internal SPI bus: %s", esp_err_to_name(err)); */
    /*     return err; */
    /* } */

    spi_bus_config_t spi3_cfg = {
        .mosi_io_num = CONFIG_EXT_SPI_BUS_MOSI_GPIO,
        .miso_io_num = CONFIG_EXT_SPI_BUS_MISO_GPIO,
        .sclk_io_num = CONFIG_EXT_SPI_BUS_SCLK_GPIO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4096,
    };

    esp_err_t err = spi_manager_init_bus(SPI3_HOST, &spi3_cfg, SDSPI_DEFAULT_DMA);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Failed to init extension SPI bus: %s", esp_err_to_name(err));
        return err;
    }

    return ESP_OK;
}
