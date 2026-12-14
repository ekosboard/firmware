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
    plan->decimals = -1;

    size_t n;
    const char *s = trimmed(get(ctx, "decimals"), &n);
    if (n > 0)
    {
        if (n == 1 && s[0] >= '0' && s[0] <= '0' + JV_DECIMALS_MAX)
            plan->decimals = s[0] - '0';
        else
            plan->decimals_bad = true;
    }

    s = trimmed(get(ctx, "authorization"), &n);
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

        size_t nl, nu, np, nn;
        const char *label = trimmed(setting(get, ctx, "label", k), &nl);
        const char *url = trimmed(setting(get, ctx, "url", k), &nu);
        const char *path = trimmed(setting(get, ctx, "path", k), &np);
        const char *unit = trimmed(setting(get, ctx, "unit", k), &nn);
        line->active = (k == 1) || nl > 0 || nu > 0 || np > 0 || nn > 0;
        if (!line->active)
            continue;
        plan->active++;

        copy_text(line->label, sizeof(line->label), label, nl);
        copy_text(line->unit, sizeof(line->unit), unit, nn);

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
        case JV_NO_ANSWER:          return "No answer";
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
        default:                    return "--";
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

jv_state_t jv_format(const jp_value_t *v, int decimals, char *out, size_t cap)
{
    if (cap < JV_TEXT_MAX)
        return JV_NO_MEMORY;
    out[0] = '\0';
    jv_state_t st;
    switch (v->type)
    {
        case JP_BOOL:
            snprintf(out, cap, "%s", v->boolean ? "on" : "off");
            return JV_OK;
        case JP_NUMBER:
            if (v->number_too_long)
                return JV_NOT_A_VALUE;
            st = format_number(strtod(v->number, NULL), decimals, out, cap);
            if (st != JV_OK)
                out[0] = '\0';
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
                    return JV_OK;
                out[0] = '\0';          /* too big for a double: shown as the text it is */
            }
            return format_text(v->text, v->truncated, out, cap);
        }
        case JP_NULL:
            return JV_NO_VALUE;
        case JP_OBJECT:
        case JP_ARRAY:
        default:
            return JV_NOT_A_VALUE;
    }
}

jv_state_t jv_read(const char *body, size_t len, const jv_line_t *line, int decimals, char *out, size_t cap)
{
    if (cap > 0)
        out[0] = '\0';
    if (body == NULL || len == 0)
        return JV_NOT_JSON;
    jp_value_t v;
    const jv_state_t st = jv_state_from_extract(jp_extract(body, len, &line->steps, &v));
    if (st != JV_OK)
        return st;
    return jv_format(&v, decimals, out, cap);
}

/* ------------------------------------------------------------------------------------------------ layout */

/* The largest size of the list (the fonts of the project) whose line is at most `room` px. A font of size px has a line
 * about 1.17 times as high. */
static uint8_t fit_px(int room, const uint8_t *sizes, size_t count)
{
    for (size_t i = 0; i < count; i++)
        if (sizes[i] * 117 / 100 + 1 <= room)
            return sizes[i];
    return sizes[count - 1];
}

jv_style_t jv_style(uint8_t rows, uint16_t w, uint16_t h)
{
    static const uint8_t value_sizes[] = { 64, 48, 32, 28, 24, 22, 18 };
    static const uint8_t small_sizes[] = { 22, 18, 16, 14 };
    jv_style_t st;
    memset(&st, 0, sizeof(st));
    if (rows < 1)
        rows = 1;
    if (rows > JV_LINES)
        rows = JV_LINES;

    const int clear = 8;                        /* kept clear on every side: the frame and the margin */
    const int inner_h = (int)h - 2 * clear;
    st.row_h = (uint16_t)(inner_h > rows ? inner_h / rows : 1);

    /* Room for a value of 48 px (about 57 px high) next to its label, or for a label and a value of 48 px one above the
     * other: stacked when the row is at least 100 px high and wide enough for the label above the value. */
    st.stacked = st.row_h >= 100 && w >= 240;
    if (st.stacked)
    {
        st.label_px = fit_px(st.row_h / 4, small_sizes, sizeof(small_sizes));
        const int label_h = st.label_px * 117 / 100 + 1;
        st.value_px = fit_px(st.row_h - label_h - 6, value_sizes, sizeof(value_sizes));
    }
    else
    {
        st.value_px = fit_px(st.row_h - 4, value_sizes, sizeof(value_sizes));
        if (st.value_px > 48)
            st.value_px = 48;                   /* side by side the value shares the width with the label */
        st.label_px = fit_px(st.row_h - 4, small_sizes, sizeof(small_sizes));
        if (st.label_px > 22)
            st.label_px = 22;
    }
    st.unit_px = st.value_px >= 48 ? 28 : (st.value_px >= 28 ? 22 : 18);
    st.message_px = st.value_px >= 28 ? 22 : st.value_px;
    if (st.message_px > 22)
        st.message_px = 22;
    return st;
}
