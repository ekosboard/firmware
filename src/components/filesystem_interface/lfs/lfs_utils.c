#include "esp_err.h"
#include "esp_log.h"
#include "filesystem_interface.h"
#include "dirent.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>


/* List and logs all files founds in LFS_BASE_PATH */
esp_err_t list_files_lfs()
{
    DIR *dir = opendir(LFS_BASE_PATH);
    if (dir == NULL) {
        ESP_LOGE("LS LittleFS", "Failed to open directory %s", LFS_BASE_PATH);
        return ESP_FAIL;
    }

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL)
    {
        if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0)
        {
            ESP_LOGI("LS LittleFS", "Found file: %s", entry->d_name);
        }
    }

    closedir(dir);
    return ESP_OK;
}

/**
 * @brief Builds the full path to a file stored in the LFS partition.
 *
 * This helper concatenates the base path, subdirectory, and filename
 * into a single full path string.
 *
 * @param dir         Subdirectory (e.g. LFS_TEMPLATE_DIR or LFS_INSTANCE_DIR)
 * @param filename    File name (e.g. "status_bar.json")
 * @param out_path    Output buffer for the resulting path
 * @param out_size    Size of the output buffer
 *
 * @return ESP_OK on success, or ESP_FAIL if the buffer size is insufficient
 *         or any argument is invalid.
 */
static esp_err_t lfs_build_path(const char *dir, const char *filename, char *out_path, size_t out_size)
{
    if (!dir || !filename || !out_path)
        return ESP_FAIL;

    int written = snprintf(out_path, out_size,"%s/%s/%s", LFS_BASE_PATH, dir, filename);
    if (written < 0 || written >= out_size)
    {
        return ESP_FAIL; // buffer trop petit
    }

    return ESP_OK;
}

/**
 * @brief Returns the full path to a template file.
 *
 * Builds the complete path to a template JSON file stored in the
 * LFS template directory.
 *
 * @param filename    JSON file name (e.g. "status_bar.json")
 * @param out_path    Output buffer for the resulting path
 * @param out_size    Size of the output buffer
 *
 * @return ESP_OK on success, or ESP_FAIL if the buffer size is insufficient
 *         or any argument is invalid.
 */
esp_err_t lfs_get_template_path(const char *filename, char *out_path, size_t out_size)
{
    return lfs_build_path(LFS_TEMPLATE_DIR, filename, out_path, out_size);
}

/**
 * @brief Returns the full path to an instance file.
 *
 * Builds the complete path to an instance JSON file stored in the
 * LFS instance directory.
 *
 * @param filename    JSON file name (e.g. "status_bar.json")
 * @param out_path    Output buffer for the resulting path
 * @param out_size    Size of the output buffer
 *
 * @return ESP_OK on success, or ESP_FAIL if the buffer size is insufficient
 *         or any argument is invalid.
 */
esp_err_t lfs_get_instance_path(const char *filename, char *out_path, size_t out_size)
{
    return lfs_build_path(LFS_INSTANCE_DIR, filename, out_path, out_size);
}

/* Checks if a file exists on the LFS */
/* @Parameters: */
/*     - path: Path to the file to check. */
/* @Return: */
/*     - ESP_OK: The file exists on the file system. */
/*     - ESP_FAIL: The file does not exist on the file system. */
esp_err_t check_file_lfs(const char *path)
{
    struct stat st;

    if (stat(path, &st) == 0)
    {
        return ESP_OK;
    }

    ESP_LOGI("CHECK FILE LFS", "path: %s", path);
    return ESP_FAIL;
}

/* One writer at a time: the temporary name "<path>.tmp" is fixed, so two writes of the same file (HTTP
 * handler and widget task, for example) must not overlap. Created on first use. */
static SemaphoreHandle_t s_write_lock;

static SemaphoreHandle_t write_lock(void)
{
    if (s_write_lock == NULL)
    {
        SemaphoreHandle_t mutex = xSemaphoreCreateMutex();
        SemaphoreHandle_t expected = NULL;

        if (mutex != NULL && !__atomic_compare_exchange_n(&s_write_lock, &expected, mutex, false,
                                                          __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
        {
            vSemaphoreDelete(mutex);    /* another task created it first */
        }
    }
    return s_write_lock;
}

/* Writes data to a file on the LFS, replacing the previous content atomically */
/* @Parameters: */
/*     - path: Path to the file where data should be written. */
/*     - data: The data to write to the file. */
/* @Behavior: */
/*     - esp_littlefs syncs a file as soon as it is opened for writing, so fopen(path, "wb") commits an */
/*       EMPTY file at once and a power cut before fclose() leaves it empty (seen on the board: about */
/*       one reset in two during the writes). The data is therefore written to "<path>.tmp" and the */
/*       file is renamed over the destination: LittleFS commits a rename atomically, so after a power */
/*       cut the file holds either the old or the new content. A stale ".tmp" is removed at mount. */
/*     - Writes are serialised by a mutex (same temporary name for every writer of a file). */
/* @Return: */
/*     - ESP_OK: Successfully wrote data to the file. */
/*     - ESP_FAIL: Failed to write data to the file. */
esp_err_t write_file_lfs(const char *path, char *data)
{
    /* Not the content: instances hold API keys and passwords, and the serial port is read by anyone. */
    ESP_LOGI("WRITE LFS", "Path: %s (%u bytes)", path, (unsigned)strlen(data));

    char tmp_path[MAX_PATH_LEN + 8];
    int n = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
    if (n < 0 || n >= (int)sizeof(tmp_path))
    {
        ESP_LOGE("WRITE LFS", "Path too long: %s", path);
        return ESP_FAIL;
    }

    SemaphoreHandle_t lock = write_lock();
    if (lock != NULL)
        xSemaphoreTake(lock, portMAX_DELAY);

    esp_err_t result = ESP_FAIL;
    FILE *f = fopen(tmp_path, "wb");
    if (f == NULL)
    {
        ESP_LOGI("WRITE LFS", "Failed to open file for writing, errno: %d", errno);
    }
    else
    {
        /* A failure (e.g. no space left) shows up in fwrite() or fclose(). */
        size_t len = strlen(data);
        bool ok = (fwrite(data, 1, len, f) == len);
        ok = (fclose(f) == 0) && ok;
        if (!ok)
        {
            ESP_LOGE("WRITE LFS", "Failed to write %s", tmp_path);
            remove(tmp_path);
        }
        else if (rename(tmp_path, path) != 0)
        {
            ESP_LOGE("WRITE LFS", "Failed to rename %s, errno: %d", tmp_path, errno);
            remove(tmp_path);
        }
        else
        {
            result = ESP_OK;
        }
    }

    if (lock != NULL)
        xSemaphoreGive(lock);
    return result;
}

