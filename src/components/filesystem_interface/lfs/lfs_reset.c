#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "esp_log.h"
#include "filesystem_interface.h"

static const char *TAG = "lfs_reset";

/* What the user owns on LittleFS (factory reset):
 *   - instance/<widget_type>.json                the widgets as the user placed and configured them
 *   - widget_index_screen_<n>.json               which widgets are on which screen
 *   - screens_schedule.json                      the time slots of the screens
 *   - <anything>.tmp                             the leftover of an interrupted write_file_lfs()
 * What it does not touch: template/ and widget_template_list.json. They are derived from the application
 * image (widget_templates_sync() rewrites whatever is missing or different at every boot). */
#define USER_FILE_INDEX_PREFIX      "widget_index_screen_"
#define USER_FILE_SCHEDULE          "screens_schedule.json"

static bool ends_with(const char *name, const char *suffix)
{
    size_t n = strlen(name), s = strlen(suffix);
    return n >= s && strcmp(name + n - s, suffix) == 0;
}

static bool is_user_file_in_root(const char *name)
{
    return strncmp(name, USER_FILE_INDEX_PREFIX, strlen(USER_FILE_INDEX_PREFIX)) == 0
        || strcmp(name, USER_FILE_SCHEDULE) == 0
        || ends_with(name, ".tmp");
}

/* Finds ONE regular file of `dir` (any file, or one that is_user_file_in_root() accepts) and copies its name to `name`.
 * Returns true when there is one. The directory is closed before the caller unlinks the file. */
static bool find_one(const char *dir, bool all_files, char *name, size_t name_size)
{
    DIR *d = opendir(dir);
    if (d == NULL)
        return false;

    bool found = false;
    struct dirent *e;
    while ((e = readdir(d)) != NULL)
    {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
            continue;
        if (e->d_type == DT_DIR)
            continue;
        /* instance/ ships with a ".gitkeep" (the image tool does not keep empty directories): not user data */
        if (all_files && e->d_name[0] == '.')
            continue;
        if (!all_files && !is_user_file_in_root(e->d_name))
            continue;
        if (strlen(e->d_name) >= name_size)
            continue;
        strcpy(name, e->d_name);
        found = true;
        break;
    }
    closedir(d);
    return found;
}

static esp_err_t erase_in(const char *dir, bool all_files, int *removed)
{
    esp_err_t result = ESP_OK;
    char name[64];

    /* One file per pass, the directory closed in between: removing entries while a directory is being read
     * is not something LittleFS promises to handle. A hundred files is far above what exists. */
    for (int pass = 0; pass < 100 && find_one(dir, all_files, name, sizeof(name)); pass++)
    {
        char path[MAX_PATH_LEN + 64];
        if (snprintf(path, sizeof(path), "%s/%s", dir, name) >= (int)sizeof(path))
            break;
        if (unlink(path) != 0)
        {
            ESP_LOGE(TAG, "could not remove %s (errno %d)", path, errno);
            result = ESP_FAIL;
            break;
        }
        ESP_LOGI(TAG, "removed %s", path);
        (*removed)++;
    }
    return result;
}

/* Removes everything the user owns on LittleFS (see above). `removed` counts the files. ESP_OK when nothing
 * is left, ESP_FAIL when a removal failed. Idempotent: running it again after a power cut finishes the job. */
esp_err_t lfs_erase_user_data(int *removed)
{
    int count = 0;
    esp_err_t r1 = erase_in(LFS_BASE_PATH "/" LFS_INSTANCE_DIR, true, &count);
    esp_err_t r2 = erase_in(LFS_BASE_PATH, false, &count);

    if (removed != NULL)
        *removed = count;
    return (r1 == ESP_OK && r2 == ESP_OK) ? ESP_OK : ESP_FAIL;
}
