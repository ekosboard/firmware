#include <dirent.h>
#include <string.h>
#include <unistd.h>
#include "esp_err.h"
#include "esp_log.h"
#include "esp_littlefs.h"
#include "esp_timer.h"
#include "filesystem_interface.h"

static esp_vfs_littlefs_conf_t conf = {
    .base_path = LFS_BASE_PATH,
    .partition_label = "littlefs",
    .format_if_mount_failed = false,
    .dont_mount = false,
};

/* Removes the "<file>.tmp" left by a power cut during write_file_lfs() (see lfs_utils.c). */
static void remove_stale_tmp(const char *dir_path)
{
    DIR *d = opendir(dir_path);
    if (d == NULL)
        return;

    struct dirent *e;
    while ((e = readdir(d)) != NULL)
    {
        size_t len = strlen(e->d_name);
        if (len > 4 && strcmp(e->d_name + len - 4, ".tmp") == 0)
        {
            char path[320];
            if (snprintf(path, sizeof(path), "%s/%s", dir_path, e->d_name) >= (int)sizeof(path))
                continue;
            if (unlink(path) == 0)
                ESP_LOGW("MOUNT LittleFS", "removed stale %s (power cut during a write)", path);
        }
    }
    closedir(d);
}

/* The widget templates are embedded in the application image: widget_templates_sync() writes them to
 * template/ right after the mount. A missing or empty template/ is therefore normal on a board whose
 * LittleFS was never flashed or was just formatted: only report what is there. */
static void check_templates(void)
{
    DIR *d = opendir(LFS_BASE_PATH "/" LFS_TEMPLATE_DIR);
    if (d == NULL)
    {
        ESP_LOGW("MOUNT LittleFS", "%s/%s is missing: the firmware writes its widget templates at start",
                 LFS_BASE_PATH, LFS_TEMPLATE_DIR);
        return;
    }

    int count = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL)
    {
        if (e->d_name[0] != '.')
            count++;
    }
    closedir(d);

    if (count == 0)
        ESP_LOGW("MOUNT LittleFS", "%s/%s is empty: the firmware writes its widget templates at start",
                 LFS_BASE_PATH, LFS_TEMPLATE_DIR);
    else
        ESP_LOGI("MOUNT LittleFS", "%d widget template files in %s/%s", count, LFS_BASE_PATH, LFS_TEMPLATE_DIR);
}

/* Mounts the LittleFS partition for file access */
/* @Parameters: */
/*     - None */
/* @Behavior: */
/*     - Does nothing (returns ESP_OK) if the partition is already mounted: it is mounted once at */
/*       boot by setup_persistent_state() and never unmounted. */
/*     - Attempts to mount the LittleFS partition using the configured settings. */
/*     - Logs an error if mounting fails. */
/*     - Retrieves and logs the total and used space of the partition if successful. */
/* @Return: */
/*     - ESP_OK if mounting is successful. */
/*     - ESP_FAIL if mounting fails (e.g., partition not found or initialization error). */
esp_err_t mount_lfs()
{
    if (esp_littlefs_mounted(conf.partition_label))
    {
        return ESP_OK;
    }

    ESP_LOGI("MOUNT LittleFS", );

    int64_t t0 = esp_timer_get_time();
    bool formatted = false;

    esp_err_t ret = esp_vfs_littlefs_register(&conf);
    if (ret == ESP_FAIL)
    {
        /* Not a LittleFS (blank or foreign content), or damaged: format it, but say so. */
        ESP_LOGE("MOUNT LittleFS", "Mount failed: FORMATTING the partition, widget lists, instances, templates and the schedule are lost");
        conf.format_if_mount_failed = true;
        ret = esp_vfs_littlefs_register(&conf);
        formatted = (ret == ESP_OK);
    }
    if (ret != ESP_OK)
    {
        if (ret == ESP_FAIL)
        {
            ESP_LOGE("MOUNT LittleFS", "Failed to mount or format filesystem");
        }
        else if (ret == ESP_ERR_NOT_FOUND)
        {
            ESP_LOGE("MOUNT LittleFS", "Failed to find LittleFS partition");
        }
        else
        {
            ESP_LOGE("MOUNT LittleFS", "Failed to initialize LittleFS (%s)", esp_err_to_name(ret));
        }
        return ESP_FAIL;
    }

    size_t total = 0, used = 0;
    ret = esp_littlefs_info(conf.partition_label, &total, &used);
    if (ret != ESP_OK)
    {
        ESP_LOGE("MOUNT LittleFS", "Failed to get LittleFS partition information (%s)", esp_err_to_name(ret));
    }
    else
    {
        ESP_LOGI("MOUNT LittleFS", "Partition size: total: %d, used: %d", total, used);
    }
    ESP_LOGI("MOUNT LittleFS", "mounted%s in %lld ms", formatted ? " after a format" : "",
             (long long)((esp_timer_get_time() - t0) / 1000));
    remove_stale_tmp(LFS_BASE_PATH);
    remove_stale_tmp(LFS_BASE_PATH "/" LFS_INSTANCE_DIR);
    check_templates();

    return ESP_OK;
}

/* Unmounts the LittleFS partition. Not used by the firmware: LittleFS stays mounted for the whole run. */
/* @Parameters: */
/*     - None */
/* @Behavior: */
/*     - Unregisters the LittleFS partition, making it unavailable for further file operations. */
/* @Return: */
/*     - ESP_OK if unmounting is successful. */
/*     - ESP_FAIL if an error occurs. */
esp_err_t unmount_lfs()
{
    ESP_LOGI("UNMOUNT LittleFS",);
    esp_err_t err = esp_vfs_littlefs_unregister(conf.partition_label);
    if (err != ESP_OK)
    {
        return ESP_FAIL;
    }

    return ESP_OK;
}
