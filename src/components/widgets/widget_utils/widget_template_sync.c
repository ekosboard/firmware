#include "cJSON.h"
#include "esp_err.h"
#include "esp_log.h"
#include "filesystem_interface.h"
#include "widget.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *TAG = "widget_templates_sync";

/* True when the file holds exactly `len` bytes equal to `data`. Reads in small blocks: no heap. */
static bool file_has_content(const char *path, const char *data, size_t len)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL)
        return false;

    char block[128];
    size_t offset = 0;
    bool same = true;
    while (same)
    {
        size_t n = fread(block, 1, sizeof(block), f);
        if (n == 0)
            break;
        if (offset + n > len || memcmp(block, data + offset, n) != 0)
            same = false;
        offset += n;
    }
    fclose(f);
    return same && offset == len;
}

static bool is_embedded(const char *file_name)
{
    for (const widget_template_embedded_t *e = widget_template_table; e->file_name != NULL; e++)
    {
        if (strcmp(e->file_name, file_name) == 0)
            return true;
    }
    return false;
}

/* Removes ONE file of template/ that is not in the table. Returns true if a file was removed
 * (the directory is read again from the start: unlinking while reading it is not safe). */
static bool remove_one_foreign_template(int *failed)
{
    DIR *d = opendir(LFS_BASE_PATH "/" LFS_TEMPLATE_DIR);
    if (d == NULL)
        return false;

    char name[64];
    char path[MAX_PATH_LEN];
    struct dirent *e;
    while ((e = readdir(d)) != NULL)
    {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0 || is_embedded(e->d_name))
            continue;
        /* e is invalid once the directory is closed: keep a copy of the name */
        if (strlcpy(name, e->d_name, sizeof(name)) >= sizeof(name))
        {
            ESP_LOGW(TAG, "template/ holds a file with a very long name, left alone");
            continue;
        }
        if (lfs_get_template_path(name, path, sizeof(path)) != ESP_OK)
            continue;

        closedir(d);
        if (unlink(path) == 0)
        {
            ESP_LOGW(TAG, "removed template/%s (not a widget of this firmware)", name);
            return true;
        }
        ESP_LOGE(TAG, "cannot remove template/%s (errno %d)", name, errno);
        (*failed)++;
        return false;   /* do not loop forever on a file that cannot be removed */
    }
    closedir(d);
    return false;
}

esp_err_t widget_templates_sync(void)
{
    int up_to_date = 0, written = 0, removed = 0, failed = 0;

    if (mkdir(LFS_BASE_PATH "/" LFS_TEMPLATE_DIR, 0777) != 0 && errno != EEXIST)
        ESP_LOGE(TAG, "cannot create template/ (errno %d)", errno);
    if (mkdir(LFS_BASE_PATH "/" LFS_INSTANCE_DIR, 0777) != 0 && errno != EEXIST)
        ESP_LOGE(TAG, "cannot create instance/ (errno %d)", errno);

    cJSON *index = cJSON_CreateArray();

    for (const widget_template_embedded_t *e = widget_template_table; e->file_name != NULL; e++)
    {
        char path[MAX_PATH_LEN];
        if (lfs_get_template_path(e->file_name, path, sizeof(path)) != ESP_OK)
        {
            ESP_LOGE(TAG, "%s: path too long", e->file_name);
            failed++;
            continue;
        }

        if (file_has_content(path, e->content, strlen(e->content)))
        {
            up_to_date++;
        }
        else if (write_file_lfs(path, (char *)e->content) == ESP_OK)
        {
            ESP_LOGI(TAG, "template/%s written", e->file_name);
            written++;
        }
        else
        {
            ESP_LOGE(TAG, "template/%s: write FAILED", e->file_name);
            failed++;
            continue;   /* not listed: the catalogue only lists what the board can serve */
        }
        if (index)
            cJSON_AddItemToArray(index, cJSON_CreateString(e->file_name));
    }

    while (remove_one_foreign_template(&failed))
        removed++;

    /* The catalogue (GET /api/ui/widgets/available): the templates of the compiled widgets. */
    char *index_str = index ? cJSON_Print(index) : NULL;
    if (index_str)
    {
        char index_path[MAX_PATH_LEN];
        snprintf(index_path, sizeof(index_path), "%s/%s", LFS_BASE_PATH, WIDGET_TEMPLATE_INDEX);
        if (!file_has_content(index_path, index_str, strlen(index_str)) &&
                write_file_lfs(index_path, index_str) != ESP_OK)
        {
            ESP_LOGE(TAG, "%s: write FAILED", WIDGET_TEMPLATE_INDEX);
            failed++;
        }
    }
    else
    {
        ESP_LOGE(TAG, "cannot build the catalogue index (out of memory)");
        failed++;
    }
    free(index_str);
    cJSON_Delete(index);

    ESP_LOGI(TAG, "%d templates up to date, %d written, %d removed, %d failed", up_to_date, written, removed, failed);
    return failed == 0 ? ESP_OK : ESP_FAIL;
}
