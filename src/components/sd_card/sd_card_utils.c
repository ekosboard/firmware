#include "sd_card.h"
#include "sd_card_utils.h"
#include "esp_err.h"
#include <dirent.h>
#include <sys/stat.h>
#include "errno.h"
#include "string.h"
#include "stdio.h"

#define SD_CARD_MAX_PATH_LEN (sizeof(CONFIG_SD_CARD_MOUNT_POINT) + 128)

static esp_err_t build_full_path(const char *path, char *out, size_t out_size)
{
    int written = snprintf(out, out_size, "%s%s", CONFIG_SD_CARD_MOUNT_POINT, path);
    if (written < 0 || (size_t)written >= out_size)
    {
        return ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}

esp_err_t sd_card_read_file(const char *path, void *buf, size_t buf_size, size_t *out_read_len, size_t *out_file_size)
{
    if (path == NULL || buf == NULL || out_read_len == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    if (sd_card_get_status() != SD_CARD_STATUS_MOUNTED)
    {
        return ESP_ERR_INVALID_STATE;
    }

    char full_path[SD_CARD_MAX_PATH_LEN];
    esp_err_t err = build_full_path(path, full_path, sizeof(full_path));
    if (err != ESP_OK)
    {
        return err;
    }

    FILE *f = fopen(full_path, "rb");
    if (f == NULL)
    {
        return ESP_ERR_NOT_FOUND;
    }

    fseek(f, 0, SEEK_END);
    long file_size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (file_size < 0)
    {
        fclose(f);
        return ESP_FAIL;
    }

    if (out_file_size != NULL)
    {
        *out_file_size = (size_t)file_size;
    }

    if ((size_t)file_size > buf_size)
    {
        fclose(f);
        return ESP_ERR_INVALID_SIZE;
    }

    size_t read_len = fread(buf, 1, (size_t)file_size, f);
    fclose(f);

    *out_read_len = read_len;
    return (read_len == (size_t)file_size) ? ESP_OK : ESP_FAIL;
}

static esp_err_t write_file_internal(const char *path, const void *data, size_t len, const char *mode)
{
    if (path == NULL || (data == NULL && len > 0))
    {
        return ESP_ERR_INVALID_ARG;
    }

    if (sd_card_get_status() != SD_CARD_STATUS_MOUNTED)
    {
        return ESP_ERR_INVALID_STATE;
    }

    char full_path[SD_CARD_MAX_PATH_LEN];
    esp_err_t err = build_full_path(path, full_path, sizeof(full_path));
    if (err != ESP_OK)
    {
        return err;
    }

    FILE *f = fopen(full_path, mode);
    if (f == NULL)
    {
        return ESP_FAIL;
    }

    size_t written = fwrite(data, 1, len, f);
    fclose(f);

    return (written == len) ? ESP_OK : ESP_FAIL;
}

esp_err_t sd_card_write_file(const char *path, const void *data, size_t len)
{
    return write_file_internal(path, data, len, "wb");
}

esp_err_t sd_card_append_file(const char *path, const void *data, size_t len)
{
    return write_file_internal(path, data, len, "ab");
}

esp_err_t sd_card_delete_file(const char *path)
{
    if (path == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    if (sd_card_get_status() != SD_CARD_STATUS_MOUNTED)
    {
        return ESP_ERR_INVALID_STATE;
    }

    char full_path[SD_CARD_MAX_PATH_LEN];
    esp_err_t err = build_full_path(path, full_path, sizeof(full_path));
    if (err != ESP_OK)
    {
        return err;
    }

    return (remove(full_path) == 0) ? ESP_OK : ESP_ERR_NOT_FOUND;
}

esp_err_t sd_card_file_exists(const char *path, bool *out_exists)
{
    if (path == NULL || out_exists == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    if (sd_card_get_status() != SD_CARD_STATUS_MOUNTED)
    {
        return ESP_ERR_INVALID_STATE;
    }

    char full_path[SD_CARD_MAX_PATH_LEN];
    esp_err_t err = build_full_path(path, full_path, sizeof(full_path));
    if (err != ESP_OK)
    {
        return err;
    }

    struct stat st;
    *out_exists = (stat(full_path, &st) == 0);
    return ESP_OK;
}

esp_err_t sd_card_get_file_size(const char *path, size_t *out_size)
{
    if (path == NULL || out_size == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    if (sd_card_get_status() != SD_CARD_STATUS_MOUNTED)
    {
        return ESP_ERR_INVALID_STATE;
    }

    char full_path[SD_CARD_MAX_PATH_LEN];
    esp_err_t err = build_full_path(path, full_path, sizeof(full_path));
    if (err != ESP_OK)
    {
        return err;
    }

    struct stat st;
    if (stat(full_path, &st) != 0)
    {
        return ESP_ERR_NOT_FOUND;
    }

    *out_size = (size_t)st.st_size;
    return ESP_OK;
}

esp_err_t sd_card_mkdir(const char *path)
{
    if (path == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    if (sd_card_get_status() != SD_CARD_STATUS_MOUNTED)
    {
        return ESP_ERR_INVALID_STATE;
    }

    char full_path[SD_CARD_MAX_PATH_LEN];
    esp_err_t err = build_full_path(path, full_path, sizeof(full_path));
    if (err != ESP_OK)
    {
        return err;
    }

    if (mkdir(full_path, 0775) != 0 && errno != EEXIST)
    {
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t sd_card_list_dir(const char *path, sd_card_dir_entry_t *entries,
        size_t max_entries, size_t *out_count,
        size_t *out_total_count)
{
    if (path == NULL || entries == NULL || out_count == NULL || max_entries == 0)
    {
        return ESP_ERR_INVALID_ARG;
    }

    if (sd_card_get_status() != SD_CARD_STATUS_MOUNTED)
    {
        return ESP_ERR_INVALID_STATE;
    }

    char full_path[SD_CARD_MAX_PATH_LEN];
    esp_err_t err = build_full_path(path, full_path, sizeof(full_path));
    if (err != ESP_OK)
    {
        return err;
    }

    DIR *dir = opendir(full_path);
    if (dir == NULL)
    {
        return ESP_ERR_NOT_FOUND;
    }

    size_t count = 0;
    size_t total = 0;
    struct dirent *ent;

    while ((ent = readdir(dir)) != NULL)
    {
        total++;
        if (count < max_entries)
        {
            strncpy(entries[count].name, ent->d_name, SD_CARD_MAX_FILENAME_LEN - 1);
            entries[count].name[SD_CARD_MAX_FILENAME_LEN - 1] = '\0';
            entries[count].is_dir = (ent->d_type == DT_DIR);
            if (!entries[count].is_dir)
            {
                char entry_path[SD_CARD_MAX_PATH_LEN + sizeof(ent->d_name) + 1];
                int written = snprintf(entry_path, sizeof(entry_path), "%s/%s", full_path, ent->d_name);
                if (written < 0 || (size_t)written >= sizeof(entry_path))
                {
                    entries[count].size = 0;
                }
                else
                {
                    struct stat st;
                    entries[count].size = (stat(entry_path, &st) == 0) ? (size_t)st.st_size : 0;
                }
            }
            else
            {
                entries[count].size = 0;
            }
            count++;
        }
    }

    closedir(dir);

    *out_count = count;
    if (out_total_count != NULL)
    {
        *out_total_count = total;
    }

    return ESP_OK;
}
