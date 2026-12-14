#ifndef SD_CARD_UTILS_H
#define SD_CARD_UTILS_H

#include "esp_err.h"
#include <stddef.h>

#define SD_CARD_MAX_FILENAME_LEN 64

typedef struct {
    char name[SD_CARD_MAX_FILENAME_LEN];
    bool is_dir;
    size_t size;   /* 0 for directories */
} sd_card_dir_entry_t;

#ifdef __cplusplus
extern "C" {
#endif

    /* Read a file into a caller-provided buffer. If the file is larger than
     * buf_size, only buf_size bytes are read and ESP_ERR_INVALID_SIZE is
     * returned with out_file_size set to the real size, so the caller can
     * retry with a bigger buffer. */
    esp_err_t sd_card_read_file(const char *path, void *buf, size_t buf_size,
            size_t *out_read_len, size_t *out_file_size);

    /* Write a buffer to a file, creating it or overwriting it entirely. */
    esp_err_t sd_card_write_file(const char *path, const void *data, size_t len);

    /* Append a buffer to a file, creating it if it doesn't exist yet. */
    esp_err_t sd_card_append_file(const char *path, const void *data, size_t len);

    esp_err_t sd_card_delete_file(const char *path);

    esp_err_t sd_card_file_exists(const char *path, bool *out_exists);

    esp_err_t sd_card_get_file_size(const char *path, size_t *out_size);

    esp_err_t sd_card_mkdir(const char *path);

    /* List entries in a directory into a caller-provided array. If there are
     * more entries than max_entries, only the first max_entries are written
     * and out_count equals max_entries -- check out_total_count to know if
     * anything was truncated. */
    /* @Parameters:
     *   path            - Path relative to the mount point (e.g. "/logs")
     *   entries         - Caller-allocated array of sd_card_dir_entry_t
     *   max_entries     - Capacity of the entries array
     *   out_count       - Number of entries actually written
     *   out_total_count - Optional, total number of entries found (can be NULL)
     */
    esp_err_t sd_card_list_dir(const char *path, sd_card_dir_entry_t *entries,
            size_t max_entries, size_t *out_count,
            size_t *out_total_count);

#ifdef __cplusplus
}
#endif

#endif
