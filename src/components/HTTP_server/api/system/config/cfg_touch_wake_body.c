#include "cfg_touch_wake_body.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "json_limits.h"

static void say(char *why, size_t cap, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

static void say(char *why, size_t cap, const char *fmt, ...)
{
    if (why == NULL || cap == 0)
        return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(why, cap, fmt, ap);
    va_end(ap);
}

/* One entry of `ranges`, `n` counted from 1 for the messages. */
static bool parse_range(const cJSON *item, int n, touch_wake_range_t *r, char *why, size_t cap)
{
    if (!cJSON_IsObject(item))
    {
        say(why, cap, "range %d must be an object", n);
        return false;
    }
    const cJSON *start = cJSON_GetObjectItemCaseSensitive(item, "start");
    const cJSON *end = cJSON_GetObjectItemCaseSensitive(item, "end");
    const cJSON *days = cJSON_GetObjectItemCaseSensitive(item, "days");

    uint16_t s = 0, e = 0;
    if (!cJSON_IsString(start) || !touch_wake_parse_start(start->valuestring, &s))
    {
        say(why, cap, "range %d start must be HH:MM", n);
        return false;
    }
    if (!cJSON_IsString(end) || !touch_wake_parse_end(end->valuestring, &e))
    {
        say(why, cap, "range %d end must be HH:MM or 24:00", n);
        return false;
    }
    if (s == e)
    {
        say(why, cap, "range %d start and end must differ", n);
        return false;
    }

    uint8_t mask = 0;           /* 0: `days` was not sent, every day */
    if (days != NULL)
    {
        const int count = cJSON_IsArray(days) ? cJSON_GetArraySize(days) : 0;
        if (count < 1 || count > TOUCH_WAKE_DAY_COUNT)
        {
            say(why, cap, "range %d days must be 1 to 7 different days (mon to sun)", n);
            return false;
        }
        const cJSON *d;
        cJSON_ArrayForEach(d, days)
        {
            uint8_t idx;
            if (!cJSON_IsString(d) || !touch_wake_day_parse(d->valuestring, &idx) || (mask & (1u << idx)))
            {
                say(why, cap, "range %d days must be 1 to 7 different days (mon to sun)", n);
                return false;
            }
            mask |= (uint8_t)(1u << idx);
        }
    }
    r->start = s;
    r->end = e;
    r->days = mask;
    return true;
}

bool cfg_touch_wake_body_parse(const char *buf, touch_wake_request_t *req, char *why, size_t why_cap)
{
    cJSON *root = json_parse_limited(buf);
    if (root == NULL || !cJSON_IsObject(root))
    {
        cJSON_Delete(root);
        say(why, why_cap, "Invalid JSON");
        return false;
    }

    touch_wake_request_t out;
    memset(&out, 0, sizeof(out));
    bool ok = true;

    const cJSON *enabled = cJSON_GetObjectItemCaseSensitive(root, "enabled");
    const cJSON *ranges = cJSON_GetObjectItemCaseSensitive(root, "ranges");
    if (enabled == NULL && ranges == NULL)
    {
        say(why, why_cap, "enabled or ranges is required");
        ok = false;
    }
    if (ok && enabled != NULL)
    {
        if (!cJSON_IsBool(enabled))
        {
            say(why, why_cap, "enabled must be true or false");
            ok = false;
        }
        else
        {
            out.has_enabled = true;
            out.enabled = cJSON_IsTrue(enabled);
        }
    }
    if (ok && ranges != NULL)
    {
        if (!cJSON_IsArray(ranges))
        {
            say(why, why_cap, "ranges must be an array");
            ok = false;
        }
        else if (cJSON_GetArraySize(ranges) > TOUCH_WAKE_MAX_RANGES)
        {
            say(why, why_cap, "ranges holds at most %d ranges", TOUCH_WAKE_MAX_RANGES);
            ok = false;
        }
        else
        {
            out.has_ranges = true;
            int n = 0;
            const cJSON *item;
            cJSON_ArrayForEach(item, ranges)
            {
                if (!parse_range(item, n + 1, &out.ranges[n], why, why_cap))
                {
                    ok = false;
                    break;
                }
                n++;
            }
            out.count = (uint8_t)n;
        }
    }
    cJSON_Delete(root);
    if (ok)
        *req = out;
    return ok;
}

bool cfg_touch_wake_apply(const touch_wake_cfg_t *stored, const touch_wake_request_t *req, bool available,
                          touch_wake_cfg_t *out, char *why, size_t why_cap)
{
    touch_wake_cfg_t next = *stored;
    if (req->has_enabled)
        next.enabled = req->enabled;
    if (req->has_ranges)
    {
        next.count = req->count;
        memcpy(next.ranges, req->ranges, sizeof(next.ranges));
    }
    if (req->has_enabled && req->enabled && !available)
    {
        say(why, why_cap, "this board has no touch screen that can wake it");
        return false;
    }
    if (next.enabled && next.count == 0)
    {
        say(why, why_cap, "enabled needs at least one range");
        return false;
    }
    if (!touch_wake_cfg_valid(&next))
    {
        say(why, why_cap, "Invalid touch wake setting");        /* the parser did not let this through: the stored one was not valid */
        return false;
    }
    *out = next;
    return true;
}

char *cfg_touch_wake_body_print(const touch_wake_cfg_t *cfg, bool available, const touch_wake_decision_t *decision)
{
    cJSON *root = cJSON_CreateObject();
    if (root == NULL)
        return NULL;
    bool ok = cJSON_AddBoolToObject(root, "available", available) != NULL
           && cJSON_AddBoolToObject(root, "enabled", cfg->enabled) != NULL;

    cJSON *arr = ok ? cJSON_AddArrayToObject(root, "ranges") : NULL;
    ok = ok && arr != NULL;
    for (uint8_t i = 0; ok && i < cfg->count && i < TOUCH_WAKE_MAX_RANGES; i++)
    {
        const touch_wake_range_t *r = &cfg->ranges[i];
        char hhmm[6];
        cJSON *o = cJSON_CreateObject();
        if (o == NULL)
        {
            ok = false;
            break;
        }
        cJSON_AddItemToArray(arr, o);
        touch_wake_format_minutes(r->start, hhmm);
        ok = cJSON_AddStringToObject(o, "start", hhmm) != NULL;
        touch_wake_format_minutes(r->end, hhmm);
        ok = ok && cJSON_AddStringToObject(o, "end", hhmm) != NULL;
        if (ok && r->days != 0)
        {
            cJSON *d = cJSON_AddArrayToObject(o, "days");
            ok = d != NULL;
            for (uint8_t k = 0; ok && k < TOUCH_WAKE_DAY_COUNT; k++)
                if ((r->days >> k) & 1)
                {
                    cJSON *name = cJSON_CreateString(touch_wake_day_name(k));
                    if (name == NULL)
                        ok = false;
                    else
                        cJSON_AddItemToArray(d, name);
                }
        }
    }
    ok = ok && cJSON_AddNumberToObject(root, "max_ranges", TOUCH_WAKE_MAX_RANGES) != NULL;
    if (ok && available && decision != NULL)
    {
        ok = cJSON_AddBoolToObject(root, "active", decision->active) != NULL;
        if (ok && cfg->enabled && !decision->active && decision->reason != TOUCH_WAKE_REASON_NONE)
            ok = cJSON_AddStringToObject(root, "inactive_reason", touch_wake_reason_str(decision->reason)) != NULL;
    }

    char *json = ok ? cJSON_PrintUnformatted(root) : NULL;
    cJSON_Delete(root);
    return json;
}
