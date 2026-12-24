#include "cfg_time_format_body.h"

#include "cJSON.h"

#define MSG_INVALID_JSON    "Invalid JSON"
#define MSG_TIME_FORMAT     "time_format must be \"24h\" or \"12h\""

bool cfg_time_format_body_parse(const char *buf, size_t len, time_format_t *out, const char **why)
{
    /* One flat object, nothing legitimate here has a bracket, and a brace is the one of the object: exactly one. */
    int braces = 0;
    for (size_t i = 0; i < len; i++)
    {
        if (buf[i] == '[' || buf[i] == ']')
            braces = 100;
        else if (buf[i] == '{')
            braces++;
    }
    cJSON *root = (braces == 1) ? cJSON_ParseWithOpts(buf, NULL, 1) : NULL;     /* 1: nothing may follow the object */
    if (root == NULL || !cJSON_IsObject(root))
    {
        cJSON_Delete(root);
        *why = MSG_INVALID_JSON;
        return false;
    }

    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, "time_format");
    bool ok = cJSON_IsString(item) && time_format_parse(item->valuestring, out);
    cJSON_Delete(root);
    if (!ok)
        *why = MSG_TIME_FORMAT;
    return ok;
}
