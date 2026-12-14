/* json_value: up to four values read from JSON documents served over HTTP(S) (Home Assistant, ESPHome web_server, a home
 * API), each with a label, an address, a path in the document and a unit.
 *
 * The decisions (settings, which addresses are requested, the text of a value, the states) are in
 * widget_utils/json_value_logic.c and the reader of the path in widget_utils/json_path.c, both tested on the host
 * (tests/host/run-json.sh). This file holds the request, the memory and the drawing:
 *   - DATA: widget_json_value_update_data() builds the plan, requests each distinct address once, reads the lines and fills
 *     json_value_t (the text of each row). It never draws.
 *   - VIEW: view_render() draws a json_value_t, and only that. Restyle the widget there.
 *
 * Secrets: the addresses (they can carry a token) and the authorization setting are copied into a plan, used for the
 * request, wiped and freed. Nothing of them is logged, nor is a value (the log says counts, states and durations).
 *
 * Memory: the plan (about 4 KB) and the answer (64 KB at most) are in the external RAM; the internal RAM is what a TLS
 * session needs (the update is postponed when it is short, as the calendars do). The reader allocates nothing.
 *
 * Threads: update_data and the drawing run with the LVGL lock held (the callers take it); the request is made under it, as
 * google_calendar's is (one at a time, 10 s of timeout per step: four addresses that do not answer take a while). */
#include "widget.h"
#include "widget/json_value.h"
#include "widget_autogen.h"
#include "widget_config_list.h"
#include "widget_frame.h"
#include "HTTPS_request.h"
#include "font.h"
#include "wifi.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "WIDGET_JSON_VALUE";

#define JV_PAD      8                   /* clear on every side of the box (the frame is inside it) */
#define JV_GAP      12                  /* between the label and the value */

static json_value_t s_child;

/* ================================================================================================================
 * VIEW: draws a json_value_t. No request, no setting, no decision about a value.
 * ============================================================================================================== */

static const lv_font_t *font_regular(uint8_t px)
{
    switch (px)
    {
        case 14: return &roboto_reg_14;
        case 16: return &roboto_reg_16;
        case 18: return &roboto_reg_18;
        case 24: return &roboto_reg_24;
        case 28: return &roboto_reg_28;
        case 32: return &roboto_reg_32;
        case 48: return &roboto_reg_48;
        case 64: return &roboto_reg_64;
        default: return &roboto_reg_22;
    }
}

static const lv_font_t *font_bold(uint8_t px)
{
    switch (px)
    {
        case 14: return &roboto_bold_14;
        case 16: return &roboto_bold_16;
        case 18: return &roboto_bold_18;
        case 24: return &roboto_bold_24;
        case 28: return &roboto_bold_28;
        case 32: return &roboto_bold_32;
        case 48: return &roboto_bold_48;
        case 64: return &roboto_bold_64;
        default: return &roboto_bold_22;
    }
}

static int text_width(const lv_font_t *font, const char *txt)
{
    lv_point_t size;
    lv_text_get_size(&size, txt, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x;
}

/* The next smaller size of the fonts of the project (the sizes jv_style() draws from), or the same when there is none. */
static uint8_t smaller_px(uint8_t px)
{
    static const uint8_t sizes[] = { 64, 48, 32, 28, 24, 22, 18, 16, 14 };
    for (size_t i = 0; i < sizeof(sizes); i++)
        if (sizes[i] < px)
            return sizes[i];
    return px;
}

static lv_obj_t *plain_box(lv_obj_t *parent, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(o, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(o, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(o, 0, LV_PART_MAIN);
    return o;
}

static lv_obj_t *text_label(lv_obj_t *parent, const char *text, const lv_font_t *font)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, LV_PART_MAIN);
    return l;
}

/* A label that stays on one line: at most `width` px, cut with dots. LVGL only dots a text that does not fit its height, so the
 * height is the one of a line. */
static void one_line(lv_obj_t *label, const lv_font_t *font, int width)
{
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_width(label, width);
    lv_obj_set_height(label, lv_font_get_line_height(font));
}

/* value (bold) and unit (regular) in a line, the value as large as it can be (from `value_px` down) in `avail` px; if even the
 * smallest does not fit the value is cut with dots. A state is one regular text, no unit. */
static lv_obj_t *value_group(lv_obj_t *row, const json_value_row_t *r, const jv_style_t *st, int avail)
{
    lv_obj_t *grp = plain_box(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(grp, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(grp, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);

    if (r->is_state)
    {
        uint8_t px = st->message_px;
        while (px > 14 && text_width(font_regular(px), r->text) > avail)
            px = smaller_px(px);
        lv_obj_t *l = text_label(grp, r->text, font_regular(px));
        if (text_width(font_regular(px), r->text) > avail)
            one_line(l, font_regular(px), avail);
        return grp;
    }

    const bool unit = r->unit[0] != '\0';
    uint8_t px = st->value_px;
    for (;;)
    {
        const int unit_px = px >= 48 ? 28 : (px >= 28 ? 22 : 18);
        const int need = text_width(font_bold(px), r->text) + (unit ? 6 + text_width(font_regular((uint8_t)unit_px), r->unit) : 0);
        if (need <= avail || px <= 18)
            break;
        px = smaller_px(px);
    }
    const uint8_t unit_px = px >= 48 ? 28 : (px >= 28 ? 22 : 18);
    const int unit_w = unit ? 6 + text_width(font_regular(unit_px), r->unit) : 0;
    lv_obj_t *v = text_label(grp, r->text, font_bold(px));
    if (text_width(font_bold(px), r->text) + unit_w > avail)
        one_line(v, font_bold(px), avail > unit_w ? avail - unit_w : 1);
    if (unit)
    {
        lv_obj_t *u = text_label(grp, r->unit, font_regular(unit_px));
        lv_obj_set_style_pad_left(u, 6, LV_PART_MAIN);
        lv_obj_set_style_pad_bottom(u, px / 8, LV_PART_MAIN);       /* sits near the baseline of the value */
    }
    return grp;
}

static void view_row(lv_obj_t *content, int i, int cw, bool last, const json_value_row_t *r, const jv_style_t *st)
{
    lv_obj_t *row = plain_box(content, cw, st->row_h);
    lv_obj_set_pos(row, 0, i * st->row_h);
    if (!last)
    {
        lv_obj_set_style_border_width(row, 1, LV_PART_MAIN);
        lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, LV_PART_MAIN);
        lv_obj_set_style_border_color(row, lv_color_black(), LV_PART_MAIN);
    }

    const bool has_label = r->label[0] != '\0';
    const lv_font_t *lfont = font_regular(st->label_px);
    if (st->stacked)
    {
        /* the label above, the value under it, the two centred in the row */
        const int label_h = has_label ? lv_font_get_line_height(lfont) : 0;
        const int value_h = lv_font_get_line_height(font_bold(st->value_px));
        const int top = (st->row_h - (label_h + 4 + value_h)) / 2;
        if (has_label)
        {
            lv_obj_t *l = text_label(row, r->label, lfont);
            one_line(l, lfont, cw);
            lv_obj_set_pos(l, 0, top > 0 ? top : 0);
        }
        lv_obj_t *grp = value_group(row, r, st, cw);
        lv_obj_set_pos(grp, 0, (top > 0 ? top : 0) + (has_label ? label_h + 4 : 0));
        return;
    }

    /* the label on the left (at most 40 % of the width), the value and the unit on the right */
    int label_w = 0;
    if (has_label)
    {
        label_w = text_width(lfont, r->label);
        if (label_w > cw * 40 / 100)
            label_w = cw * 40 / 100;
        lv_obj_t *l = text_label(row, r->label, lfont);
        one_line(l, lfont, label_w + 2);                /* +2: a text that fits must not be dotted for a rounding */
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
    }
    lv_obj_t *grp = value_group(row, r, st, cw - label_w - (has_label ? JV_GAP : 0));
    lv_obj_align(grp, LV_ALIGN_RIGHT_MID, 0, 0);
}

static void view_render(widget_t *widget, json_value_t *c)
{
    if (c->content == NULL)
        return;
    lv_obj_clean(c->content);

    const int cw = (int)widget->width - 2 * JV_PAD;
    const int ch = (int)widget->height - 2 * JV_PAD;
    if (cw < 1 || ch < 1)
        return;
    lv_obj_set_size(c->content, cw, ch);
    lv_obj_set_pos(c->content, 0, 0);

    if (c->rows == 0)
    {
        const lv_font_t *nf = font_regular(cw >= 300 ? 28 : 22);
        lv_obj_t *l = text_label(c->content, c->notice, nf);
        one_line(l, nf, cw);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_align(l, LV_ALIGN_CENTER, 0, 0);
        return;
    }

    const jv_style_t st = jv_style(c->rows, widget->width, widget->height);
    for (int i = 0; i < c->rows; i++)
        view_row(c->content, i, cw, i == c->rows - 1, &c->row[i], &st);
}

/* ================================================================================================================
 * DATA
 * ============================================================================================================== */

static const char *config_get(void *ctx, const char *key)
{
    return widget_config_list_get_value((widget_config_t *)ctx, key);
}

/* A plan in the external RAM (it is about 4 KB and holds secrets: wiped before it is freed). */
static jv_plan_t *plan_new(void)
{
    jv_plan_t *p = heap_caps_calloc(1, sizeof(*p), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p != NULL ? p : calloc(1, sizeof(*p));
}

static void plan_free(jv_plan_t *p)
{
    if (p == NULL)
        return;
    jv_plan_wipe(p);
    free(p);
}

static void row_set_state(json_value_row_t *r, jv_state_t st, int http)
{
    char buf[JV_TEXT_MAX];
    snprintf(r->text, sizeof(r->text), "%s", jv_state_text(st, http, buf, sizeof(buf)));
    r->is_state = true;
}

/* Fills the child from the plan: the labels and units, and `--` where nothing was read. */
static void child_from_plan(json_value_t *c, const jv_plan_t *plan)
{
    c->rows = 0;
    c->notice[0] = '\0';
    if (jv_plan_no_address(plan))
    {
        snprintf(c->notice, sizeof(c->notice), "%s", jv_state_text(JV_NO_ADDRESS, 0, NULL, 0));
        return;
    }
    for (int k = 0; k < JV_LINES; k++)
    {
        if (!plan->line[k].active)
            continue;
        json_value_row_t *r = &c->row[c->rows++];
        memset(r, 0, sizeof(*r));
        snprintf(r->label, sizeof(r->label), "%s", plan->line[k].label);
        snprintf(r->unit, sizeof(r->unit), "%s", plan->line[k].unit);
        row_set_state(r, plan->line[k].state == JV_OK ? JV_NO_DATA : plan->line[k].state, 0);
    }
}

esp_err_t widget_json_value_draw(lv_obj_t *screen)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_JSON_VALUE, &widget) != ESP_OK)
        return ESP_FAIL;

    memset(&s_child, 0, sizeof(s_child));
    widget->lv_obj = lv_obj_create(screen);
    widget->child = &s_child;

    lv_obj_set_pos(widget->lv_obj, widget->pos_x, widget->pos_y);
    lv_obj_set_size(widget->lv_obj, widget->width, widget->height);
    lv_obj_remove_flag(widget->lv_obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(widget->lv_obj, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(widget->lv_obj, 0, LV_PART_MAIN);     /* no border of the theme: the padding is the content area */
    lv_obj_set_style_radius(widget->lv_obj, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(widget->lv_obj, JV_PAD, LV_PART_MAIN);
    widget_frame_apply(widget->lv_obj, widget->width, widget->height);  /* bottom and right frame, inside the box */

    s_child.content = plain_box(widget->lv_obj, 1, 1);

    /* What the settings already say: the labels with `--`, or "No address" at once. Never "Loading...". */
    jv_plan_t *plan = plan_new();
    if (plan != NULL)
    {
        jv_plan_build(plan, config_get, widget->config);
        child_from_plan(&s_child, plan);
        plan_free(plan);
    }
    else
        snprintf(s_child.notice, sizeof(s_child.notice), "%s", jv_state_text(JV_NO_MEMORY, 0, NULL, 0));
    view_render(widget, &s_child);
    return ESP_OK;
}

esp_err_t widget_json_value_erase(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_JSON_VALUE, &widget) != ESP_OK)
        return ESP_FAIL;

    if (widget->lv_obj != NULL)
        lv_obj_delete(widget->lv_obj);
    widget->lv_obj = NULL;
    widget->child = NULL;
    s_child.content = NULL;
    return ESP_OK;
}

esp_err_t widget_json_value_update(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_JSON_VALUE, &widget) != ESP_OK)
        return ESP_FAIL;
    if (widget->lv_obj == NULL)
        return ESP_OK;                  /* never drawn: nothing to move */

    lv_obj_set_size(widget->lv_obj, widget->width, widget->height);
    lv_obj_set_pos(widget->lv_obj, widget->pos_x, widget->pos_y);
    widget_frame_apply(widget->lv_obj, widget->width, widget->height);   /* the size may have crossed the limit */
    view_render(widget, &s_child);      /* the same rows, laid out for the new size */
    return ESP_OK;
}

static jv_fetch_t fetch_kind(esp_err_t err)
{
    switch (err)
    {
        case ESP_OK:                return JV_FETCH_DONE;
        case ESP_ERR_INVALID_SIZE:  return JV_FETCH_TOO_BIG;
        case ESP_ERR_NO_MEM:        return JV_FETCH_NO_MEMORY;
        case ESP_ERR_INVALID_ARG:   return JV_FETCH_BAD_ARGS;
        default:                    return JV_FETCH_FAILED;
    }
}

static bool station_connected(void)
{
    return s_wifi_event_group != NULL && (xEventGroupGetBits(s_wifi_event_group) & WIFI_STA_CONNECTED_BIT) != 0;
}

static void log_memory(const char *when)
{
    ESP_LOGI(TAG, "%s: free internal %u (lowest ever %u), free external %u, task stack never below %u bytes free", when,
            (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
            (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)uxTaskGetStackHighWaterMark(NULL));
}

/* A state that another try can change (the network, the server, the memory), as opposed to one that the settings or the
 * document cause (a path, an address, a 401): only the first kind asks the update manager to try again. */
static bool state_is_transient(jv_state_t s, int http)
{
    return s == JV_NO_NETWORK || s == JV_NO_ANSWER || s == JV_NO_MEMORY || (s == JV_HTTP && http >= 500);
}

esp_err_t widget_json_value_update_data(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_JSON_VALUE, &widget) != ESP_OK)
        return ESP_FAIL;
    if (widget->lv_obj == NULL || widget->child != &s_child)
        return ESP_FAIL;

    jv_plan_t *plan = plan_new();
    if (plan == NULL)
    {
        ESP_LOGW(TAG, "no memory for the plan");
        return ESP_FAIL;
    }
    jv_plan_build(plan, config_get, widget->config);
    if (plan->decimals_bad)
        ESP_LOGW(TAG, "decimals is not a number from 0 to %d: the numbers are shown as the server sends them", JV_DECIMALS_MAX);
    if (plan->auth_bad)
        ESP_LOGW(TAG, "the authorization setting is too long or has a control character: nothing is requested");

    const bool link = station_connected();
    if (link && !jv_plan_no_address(plan) && heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < JV_TLS_INTERNAL_MIN)
    {
        for (int u = 0; u < plan->url_count; u++)
            if (strncmp(plan->url[u], "https://", 8) == 0)
            {
                /* A TLS session takes about 45 KB of internal RAM at its peak: while the HTTP server is up the board may not
                 * have it. What is on the screen stays, and the update manager runs this update again later. */
                ESP_LOGW(TAG, "not enough internal memory for a TLS session now (%u bytes free, %u needed): update postponed",
                        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)JV_TLS_INTERNAL_MIN);
                plan_free(plan);
                return ESP_FAIL;
            }
    }

    child_from_plan(&s_child, plan);
    if (jv_plan_no_address(plan))
    {
        view_render(widget, &s_child);
        plan_free(plan);
        ESP_LOGI(TAG, "no address set");
        return ESP_OK;
    }

    /* the state of each row; rows are the active lines in order */
    jv_state_t state[JV_LINES];
    int http[JV_LINES];
    int row_of[JV_LINES];
    int rows = 0;
    for (int k = 0; k < JV_LINES; k++)
    {
        row_of[k] = plan->line[k].active ? rows++ : -1;
        state[k] = plan->line[k].state;
        http[k] = 0;
    }

    int requests = 0;
    const int64_t t_start = esp_timer_get_time();
    log_memory("before the update");

    for (int u = 0; u < plan->url_count; u++)
    {
        bool wanted = false;
        for (int k = 0; k < JV_LINES; k++)
            if (plan->line[k].active && plan->line[k].url_index == u && state[k] == JV_OK)
                wanted = true;
        if (!wanted)
            continue;                   /* every line of this address has a problem of its own (its path): nothing to ask */

        jv_state_t addr_state = JV_OK;
        int addr_http = 0;
        char *body = NULL;
        int len = 0;
        if (!link)
            addr_state = JV_NO_NETWORK;
        else
        {
            http_header_t headers[2] = { { "Accept", "application/json" }, { NULL, NULL } };
            size_t header_count = 1;
            if (plan->authorization[0] != '\0')
                headers[header_count++] = (http_header_t){ "Authorization", plan->authorization };
            int status = -1;
            requests++;
            const esp_err_t err = https_request_limited(plan->url[u], HTTP_METHOD_GET, headers, header_count, NULL, 0, JV_BODY_MAX,
                    &body, &status, &len);
            addr_state = jv_state_from_fetch(fetch_kind(err), status, link);
            addr_http = status;
            if (err != ESP_OK)
                ESP_LOGW(TAG, "request %d failed: %s (http status %d)", u + 1, esp_err_to_name(err), status);
            else if (addr_state != JV_OK)
                ESP_LOGW(TAG, "request %d: the server answered http status %d", u + 1, status);
            else
                ESP_LOGI(TAG, "request %d: %d bytes", u + 1, len);
        }

        for (int k = 0; k < JV_LINES; k++)
        {
            if (!plan->line[k].active || plan->line[k].url_index != u || state[k] != JV_OK)
                continue;
            json_value_row_t *r = &s_child.row[row_of[k]];
            if (addr_state != JV_OK)
            {
                state[k] = addr_state;
                http[k] = addr_http;
                continue;
            }
            char text[JV_TEXT_MAX];
            state[k] = jv_read(body, (size_t)len, &plan->line[k], plan->decimals, text, sizeof(text));
            if (state[k] == JV_OK)
            {
                snprintf(r->text, sizeof(r->text), "%s", text);
                r->is_state = false;
            }
        }
        free(body);                     /* before the drawing: it is the large block */
    }

    /* the words of every row that has no value, the result of the cycle */
    int values = 0, transient = 0;
    for (int k = 0; k < JV_LINES; k++)
    {
        if (!plan->line[k].active)
            continue;
        if (state[k] == JV_OK)
            values++;
        else
        {
            row_set_state(&s_child.row[row_of[k]], state[k], http[k]);
            if (state_is_transient(state[k], http[k]))
                transient++;
        }
    }
    plan_free(plan);

    view_render(widget, &s_child);
    ESP_LOGI(TAG, "update done: %d line(s), %d with a value, %d request(s), %lld ms", rows, values, requests,
            (long long)((esp_timer_get_time() - t_start) / 1000));
    for (int k = 0; k < JV_LINES; k++)
        if (row_of[k] >= 0 && state[k] != JV_OK)
            ESP_LOGI(TAG, "line %d: state %d", k + 1, (int)state[k]);
    log_memory("after the update");

    /* A failure that another try can cure, with nothing to show, asks for a new try (the update manager). The words
     * of the other states stay on the screen: a user who set a wrong path has to read it. */
    return (values == 0 && transient > 0) ? ESP_FAIL : ESP_OK;
}
