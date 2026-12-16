#include "cfg_session_body.h"

#include "cJSON.h"

#define MSG_INVALID_JSON    "Invalid JSON"
#define MSG_DISPLAY         "display must be \"screen\" or \"silent\""

bool cfg_session_body_parse(const char *buf, size_t len, config_session_display_t *out, const char **why)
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

    const cJSON *display = cJSON_GetObjectItemCaseSensitive(root, "display");
    bool ok = cJSON_IsString(display) && config_session_display_parse(display->valuestring, out);
    cJSON_Delete(root);
    if (!ok)
        *why = MSG_DISPLAY;
    return ok;
}
