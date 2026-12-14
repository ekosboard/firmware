#ifndef SD_CARD_H
#define SD_CARD_H

#include <stdint.h>
#include "esp_err.h"

typedef enum {
    SD_CARD_STATUS_UNMOUNTED,
    SD_CARD_STATUS_MOUNTED,
    SD_CARD_STATUS_ERROR
} sd_card_status_t;

typedef struct {
    uint64_t capacity_bytes;
    uint64_t free_bytes;
    char     name[9];   /* card product name (CID), null-terminated */
} sd_card_info_t;

#ifdef __cplusplus
extern "C" {
#endif

    /* Initialize the extension SPI bus (via spi_manager) if needed, and mount
     * the SD card filesystem at CONFIG_SD_CARD_MOUNT_POINT. Idempotent: calling
     * this while already mounted returns ESP_OK without remounting. */
    /* @Return: ESP_OK on success, ESP_FAIL if the filesystem could not be
     *          mounted (card unformatted and CONFIG_SD_CARD_FORMAT_IF_MOUNT_FAILED
     *          disabled), propagates sdspi/vfs_fat errors otherwise */
    esp_err_t sd_card_mount(void);

    /* Unmount the SD card filesystem. */
    /* @Return: ESP_OK on success, ESP_ERR_INVALID_STATE if not currently mounted */
    esp_err_t sd_card_unmount(void);

    /* @Return: current mount/error status */
    sd_card_status_t sd_card_get_status(void);

    /* Fill out_info with card name, total and free space. Requires the card to
     * be mounted. */
    /* @Parameters:
     *   out_info - Output struct, filled only on ESP_OK
     */
    /* @Return: ESP_OK on success, ESP_ERR_INVALID_ARG if out_info is NULL,
     *          ESP_ERR_INVALID_STATE if not mounted */
    esp_err_t sd_card_get_info(sd_card_info_t *out_info);

#ifdef __cplusplus
}
#endif

#endif
