#include "json_limits.h"

bool json_depth_within(const char *text, int max_depth)
{
    if (text == NULL)
        return false;

    int depth = 0;
    bool in_string = false;
    for (const char *p = text; *p != '\0'; p++)
    {
        const char c = *p;
        if (in_string)
        {
            if (c == '\\')
            {
                if (p[1] == '\0')       /* an escape at the very end: nothing more to read */
                    break;
                p++;                    /* the escaped character, a quote included, does not end the string */
            }
            else if (c == '"')
                in_string = false;
        }
        else if (c == '"')
            in_string = true;
        else if (c == '[' || c == '{')
        {
            if (++depth > max_depth)
                return false;
        }
        else if ((c == ']' || c == '}') && depth > 0)
            depth--;
    }
    return true;
}

cJSON *json_parse_limited(const char *text)
{
    if (!json_depth_within(text, JSON_DEPTH_MAX))
        return NULL;
    return cJSON_Parse(text);
}

const char *json_get_string(const cJSON *item)
{
    return cJSON_IsString(item) ? item->valuestring : NULL;
}
