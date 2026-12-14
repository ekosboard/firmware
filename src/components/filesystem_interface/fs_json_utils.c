#include "filesystem_interface.h"

/* Reads a JSON file from LittleFS and parses it into a cJSON object.
 *
 * @Note:
 * - LittleFS is mounted once at boot (see filesystem_interface.h); this function does not mount it.
 *
 * @Parameters:
 *     - path: Full path of the JSON file (starting with LFS_BASE_PATH).
 *
 * @Return:
 *     - A pointer to a cJSON object representing the parsed JSON data, or NULL if an error occurs.*/
cJSON *read_json_file(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL)
    {
        return NULL;
    }

    fseek(file, 0, SEEK_END);
    long len = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (len < 0)
    {
        fclose(file);
        return NULL;
    }

    char *data = malloc(len + 1);
    if (data == NULL)
    {
        fclose(file);
        return NULL;
    }

    fread(data, 1, len, file);
    data[len] = '\0';
    fclose(file);

    // 2. Parse le JSON
    cJSON *widget_json = cJSON_Parse(data);
    free(data);
    if (widget_json == NULL)
    {
        return NULL;
    }

    return widget_json;
}
