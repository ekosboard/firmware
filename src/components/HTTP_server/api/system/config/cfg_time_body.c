#include "cfg_time_body.h"

#include "cJSON.h"

#define MSG_INVALID_JSON    "Invalid JSON"
#define MSG_EPOCH           "epoch must be a number of seconds since 1970 (2026-01-01 to 2099-12-31)"

bool cfg_time_body_parse(const char *buf, size_t len, double *epoch, const char **why)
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

    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, "epoch");
    bool ok = cJSON_IsNumber(item) && clock_epoch_in_range(item->valuedouble);
    if (ok)
        *epoch = item->valuedouble;
    cJSON_Delete(root);
    if (!ok)
        *why = MSG_EPOCH;
    return ok;
}

char *cfg_time_body_print(const clock_info_t *info, const bool *applied)
{
    cJSON *root = cJSON_CreateObject();
    if (root == NULL)
        return NULL;
    bool ok = cJSON_AddStringToObject(root, "source", clock_source_name(info->source)) != NULL;
    if (ok && info->source != CLOCK_SOURCE_NONE)
        ok = cJSON_AddNumberToObject(root, "epoch", (double)info->epoch_s) != NULL;
    if (ok && info->source != CLOCK_SOURCE_NONE && info->has_age)
        ok = cJSON_AddNumberToObject(root, "age_s", (double)info->age_s) != NULL;
    if (ok && applied != NULL)
        ok = cJSON_AddBoolToObject(root, "applied", *applied) != NULL;

    char *json = ok ? cJSON_PrintUnformatted(root) : NULL;
    cJSON_Delete(root);
    return json;
}
