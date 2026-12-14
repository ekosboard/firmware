#include "json_value_logic.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* See json_value_logic.h. */

/* ------------------------------------------------------------------------------------------------ settings */

static bool is_blank(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

/* The setting without the blanks around it. *n is its length. NULL gives "". */
static const char *trimmed(const char *s, size_t *n)
{
    if (s == NULL)
    {
        *n = 0;
        return "";
    }
    while (is_blank(*s))
        s++;
    size_t len = strlen(s);
    while (len > 0 && is_blank(s[len - 1]))
        len--;
    *n = len;
    return s;
}

/* A text for the screen: at most cap - 1 bytes, cut on a character, controls shown as blanks. */
static void copy_text(char *dst, size_t cap, const char *src, size_t n)
{
    if (n > cap - 1)
        n = cap - 1;
    jp_utf8_trim_end(src, &n);
    for (size_t i = 0; i < n; i++)
    {
        const unsigned char c = (unsigned char)src[i];
        dst[i] = (c < 0x20 || c == 0x7f) ? ' ' : (char)c;
    }
    dst[n] = '\0';
}

static bool has_control(const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if ((unsigned char)s[i] < 0x20 || (unsigned char)s[i] == 0x7f)
            return true;
    return false;
}

static const char *setting(jv_setting_fn get, void *ctx, const char *name, int k)
{
    char key[16];
    snprintf(key, sizeof(key), "%s_%d", name, k);
    return get(ctx, key);
}

void jv_plan_build(jv_plan_t *plan, jv_setting_fn get, void *ctx)
{
    memset(plan, 0, sizeof(*plan));

    size_t n;
    const char *s = trimmed(get(ctx, "authorization"), &n);
    if (n > JV_AUTH_MAX || has_control(s, n))
        plan->auth_bad = true;                  /* not truncated (a cut token is a wrong token), not sent: a control character
                                                 * would end the header and start another */
    else
    {
        memcpy(plan->authorization, s, n);
        plan->authorization[n] = '\0';
    }

    jv_state_t url_state = JV_NO_ADDRESS;       /* of the address the next line reuses */
    int url_index = -1;
    for (int k = 1; k <= JV_LINES; k++)
    {
        jv_line_t *line = &plan->line[k - 1];
        line->url_index = -1;
        line->decimals = -1;

        size_t nl, nu, np, nn, nd;
        const char *label = trimmed(setting(get, ctx, "label", k), &nl);
        const char *url = trimmed(setting(get, ctx, "url", k), &nu);
        const char *path = trimmed(setting(get, ctx, "path", k), &np);
        const char *unit = trimmed(setting(get, ctx, "unit", k), &nn);
        const char *dec = trimmed(setting(get, ctx, "decimals", k), &nd);
        line->active = (k == 1) || nl > 0 || nu > 0 || np > 0 || nn > 0;
        if (!line->active)
            continue;
        plan->active++;

        copy_text(line->label, sizeof(line->label), label, nl);
        copy_text(line->unit, sizeof(line->unit), unit, nn);
        if (nd > 0)
        {
            if (nd == 1 && dec[0] >= '0' && dec[0] <= '0' + JV_DECIMALS_MAX)
                line->decimals = dec[0] - '0';
            else
                plan->decimals_bad = true;
        }

        if (nu > 0)
        {
            url_state = JV_BAD_ADDRESS;
            url_index = -1;
            if (nu <= HTTPS_URL_MAX_LEN)
            {
                char *slot = plan->url[plan->url_count];
                memcpy(slot, url, nu);
                slot[nu] = '\0';
                if (https_url_is_valid(slot))
                {
                    int found = -1;
                    for (int u = 0; u < plan->url_count; u++)
                        if (strcmp(plan->url[u], slot) == 0)
                            found = u;
                    if (found >= 0)
                        memset(slot, 0, nu + 1);        /* the same address as an earlier line: requested once */
                    else
                        found = plan->url_count++;
                    url_state = JV_OK;
                    url_index = found;
                }
                else
                    memset(slot, 0, nu + 1);
            }
        }
        line->url_index = url_index;
        line->state = url_state;
        if (line->state != JV_OK)
            continue;

        if (np > JV_PATH_MAX)
        {
            line->state = JV_BAD_PATH;
            continue;
        }
        memcpy(line->path, path, np);
        line->path[np] = '\0';
        if (!jp_path_parse(line->path, &line->steps))
            line->state = JV_BAD_PATH;
    }

    if (plan->auth_bad)
        for (int k = 0; k < JV_LINES; k++)
            if (plan->line[k].active && plan->line[k].state == JV_OK)
                plan->line[k].state = JV_BAD_AUTH;      /* nothing is requested with a header that cannot be sent */
}

bool jv_plan_no_address(const jv_plan_t *plan)
{
    for (int k = 0; k < JV_LINES; k++)
        if (plan->line[k].active && plan->line[k].state != JV_NO_ADDRESS)
            return false;
    return true;
}

void jv_plan_wipe(jv_plan_t *plan)
{
    volatile char *p = (volatile char *)plan;
    for (size_t i = 0; i < sizeof(*plan); i++)
        p[i] = 0;
}

/* ------------------------------------------------------------------------------------------------ states */

jv_state_t jv_state_from_fetch(jv_fetch_t f, int http_status, bool link)
{
    switch (f)
    {
        case JV_FETCH_TOO_BIG:      return JV_TOO_LARGE;
        case JV_FETCH_NO_MEMORY:    return JV_NO_MEMORY;
        case JV_FETCH_BAD_ARGS:     return JV_BAD_ADDRESS;
        case JV_FETCH_FAILED:       return link ? JV_NO_ANSWER : JV_NO_NETWORK;
        case JV_FETCH_DONE:
        default:
            return (http_status >= 200 && http_status < 300) ? JV_OK : JV_HTTP;
    }
}

jv_state_t jv_state_from_extract(jp_result_t r)
{
    switch (r)
    {
        case JP_FOUND:      return JV_OK;
        case JP_NOT_FOUND:  return JV_PATH_NOT_FOUND;
        case JP_TOO_DEEP:   return JV_TOO_DEEP;
        case JP_NOT_JSON:
        default:            return JV_NOT_JSON;
    }
}

const char *jv_state_text(jv_state_t s, int http_status, char *buf, size_t cap)
{
    switch (s)
    {
        case JV_NO_ADDRESS:         return "No address";
        case JV_BAD_ADDRESS:        return "Bad address";
        case JV_BAD_PATH:           return "Bad path";
        case JV_BAD_AUTH:           return "Bad authorization";
        case JV_NO_NETWORK:         return "No network";
        case JV_NO_ANSWER:          return "No network";    /* the design says one text for both: the log tells them apart */
        case JV_NOT_JSON:           return "Not JSON";
        case JV_PATH_NOT_FOUND:     return "Path not found";
        case JV_TOO_LARGE:          return "Response too large";
        case JV_NO_VALUE:           return "No value";
        case JV_NOT_A_VALUE:        return "Not a value";
        case JV_TOO_DEEP:           return "Too deeply nested";
        case JV_NO_MEMORY:          return "No memory";
        case JV_HTTP:
            if (buf != NULL && cap >= 12 && http_status >= 100 && http_status <= 599)
            {
                snprintf(buf, cap, "HTTP %d", http_status);
                return buf;
            }
            return "HTTP error";
        case JV_NO_DATA:
        case JV_OK:
        default:                    return "...";
    }
}

/* ------------------------------------------------------------------------------------------------ values */

static jv_state_t format_number(double d, int decimals, char *out, size_t cap)
{
    if (!isfinite(d))
        return JV_NOT_A_VALUE;                  /* 1e999 */
    if (decimals < 0 || fabs(d) >= 1e15)
        snprintf(out, cap, "%.15g", d);
    else
    {
        /* printf rounds an exact half to the even digit (0.5 -> "0", 98234.5 -> "98234"): a half goes away from zero here */
        double scale = 1.0;
        for (int i = 0; i < decimals; i++)
            scale *= 10.0;
        if (fabs(d) * scale < 1e15)
            d = round(d * scale) / scale;
        snprintf(out, cap, "%.*f", decimals, d);
    }
    /* a negative that rounds to zero: "-0.0" says nothing more than "0.0" */
    if (out[0] == '-')
    {
        bool zero = true;
        for (const char *p = out + 1; *p; p++)
            if (*p != '0' && *p != '.')
                zero = false;
        if (zero)
            memmove(out, out + 1, strlen(out));
    }
    return JV_OK;
}

static jv_state_t format_text(const char *text, bool cut, char *out, size_t cap)
{
    size_t n;
    const char *s = trimmed(text, &n);
    if (n == 0)
    {
        out[0] = '\0';
        return JV_NO_VALUE;
    }
    if (n > JV_VALUE_SHOWN || cut)
    {
        if (n > JV_VALUE_SHOWN - 3)
            n = JV_VALUE_SHOWN - 3;
        jp_utf8_trim_end(s, &n);
        while (n > 0 && is_blank(s[n - 1]))
            n--;
        copy_text(out, cap, s, n);
        strncat(out, "...", cap - strlen(out) - 1);
        return JV_OK;
    }
    copy_text(out, cap, s, n);
    return JV_OK;
}

jv_state_t jv_format(const jp_value_t *v, int decimals, char *out, size_t cap, jv_kind_t *kind_out)
{
    jv_kind_t scratch;
    jv_kind_t *kind = kind_out != NULL ? kind_out : &scratch;
    *kind = JV_KIND_ERROR;
    if (cap < JV_TEXT_MAX)
        return JV_NO_MEMORY;
    out[0] = '\0';
    jv_state_t st;
    switch (v->type)
    {
        case JP_BOOL:
            snprintf(out, cap, "%s", v->boolean ? "ON" : "OFF");
            *kind = JV_KIND_BOOL;
            return JV_OK;
        case JP_NUMBER:
            if (v->number_too_long)
                return JV_NOT_A_VALUE;
            st = format_number(strtod(v->number, NULL), decimals, out, cap);
            if (st != JV_OK)
                out[0] = '\0';
            else
                *kind = JV_KIND_NUMBER;
            return st;
        case JP_STRING:
        {
            size_t n;
            const char *s = trimmed(v->text, &n);
            if (decimals >= 0 && !v->truncated && n > 0 && n <= JP_NUMBER_MAX && jp_is_number(s, n))
            {
                char tmp[JP_NUMBER_MAX + 1];
                memcpy(tmp, s, n);
                tmp[n] = '\0';
                st = format_number(strtod(tmp, NULL), decimals, out, cap);
                if (st == JV_OK)
                {
                    *kind = JV_KIND_NUMBER;
                    return JV_OK;
                }
                out[0] = '\0';          /* too big for a double: shown as the text it is */
            }
            st = format_text(v->text, v->truncated, out, cap);
            *kind = st == JV_OK ? JV_KIND_TEXT : JV_KIND_ABSENT;
            return st;
        }
        case JP_NULL:
            *kind = JV_KIND_ABSENT;
            return JV_NO_VALUE;
        case JP_OBJECT:
        case JP_ARRAY:
        default:
            return JV_NOT_A_VALUE;
    }
}

jv_state_t jv_read(const char *body, size_t len, const jv_line_t *line, char *out, size_t cap, jv_kind_t *kind)
{
    if (cap > 0)
        out[0] = '\0';
    if (kind != NULL)
        *kind = JV_KIND_ERROR;
    if (body == NULL || len == 0)
        return JV_NOT_JSON;
    jp_value_t v;
    const jv_state_t st = jv_state_from_extract(jp_extract(body, len, &line->steps, &v));
    if (st != JV_OK)
        return st;
    return jv_format(&v, line->decimals, out, cap, kind);
}

/* ------------------------------------------------------------------------------------------------ the whole widget */

/* The hints and icons of design/SPEC.md 8.10 for the states that the cahier des charges names; the others (this widget has a
 * few more) get a hint of the same kind. */
const char *jv_notice_hint(const char *title, jv_icon_t *icon)
{
    jv_icon_t dummy;
    if (icon == NULL)
        icon = &dummy;
    *icon = JV_ICON_CLOSE;
    if (title == NULL)
        return "";
    if (strcmp(title, "No address") == 0)
    {
        *icon = JV_ICON_INFO;
        return "Add one in the app";
    }
    if (strcmp(title, "No network") == 0)
    {
        *icon = JV_ICON_WIFI_OFF;
        return "Check the Wi-Fi";
    }
    if (strcmp(title, "HTTP 401") == 0 || strcmp(title, "HTTP 403") == 0 || strcmp(title, "Bad authorization") == 0)
        return "Check the authorization";
    if (strcmp(title, "HTTP 404") == 0 || strcmp(title, "Bad address") == 0)
        return "Check the address in the app";
    if (strncmp(title, "HTTP ", 5) == 0)
        return "The server answered with an error";
    if (strcmp(title, "Not JSON") == 0)
        return "The reply is not JSON";
    if (strcmp(title, "Path not found") == 0 || strcmp(title, "Bad path") == 0)
        return "Check the paths in the app";
    if (strcmp(title, "Response too large") == 0)
        return "The reply is over 64 KB";
    if (strcmp(title, "Not a value") == 0)
        return "The path leads to a list or an object";
    if (strcmp(title, "Too deeply nested") == 0)
        return "The reply is nested too deeply";
    if (strcmp(title, "No memory") == 0)
        return "Not enough memory, trying again later";
    return "";
}
