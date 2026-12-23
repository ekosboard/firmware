/* http_button: one to four touch buttons, each one sends an HTTP GET request when pressed.
 *
 * Design: design/SPEC.md section 8.4. Settings: label_k, icon_k, url_k (k = 1 to 4); a button exists when its
 * URL is not empty. The widget reads no data: update_data does nothing.
 *
 * Secrets: a URL can carry a token (a webhook). It is never logged, nor is the request: a send only logs the
 * button number, the host and the status code. The URLs are kept in the buttons (heap, one copy each), not
 * read again from the settings at a press, which another task can replace at any time.
 *
 * Threads: everything that touches LVGL or s_hb runs with the LVGL lock held. The request itself runs in a task of
 * its own WITHOUT the lock (it lasts seconds, and the LVGL task draws the e-paper); that task takes the lock
 * to show the result. One request at a time, whatever the button.
 *
 * Touch: only a GT911 board has a touch panel. The standard variant draws a message instead of the buttons.
 */
#include "widget/http_button.h"
#include "HTTPS_request.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "font.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "http_button_logic.h"
#include "UI.h"
#include "widget.h"
#include "wifi.h"
#include "wifi_on_demand.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "WIDGET_HTTP_BUTTON";

#define HB_REQUEST_TIMEOUT_MS   8000            /* per step: connection, then the answer */
#define HB_WIFI_WAIT_MS         15000           /* a press with the station not connected waits for it this long */
#define HB_SEND_STACK           (8 * 1024)
#define HB_SEND_PRIORITY        3

typedef enum {
    HB_STATE_NORMAL,
    HB_STATE_SENDING,
    HB_STATE_FAILED,
} hb_state_t;

typedef struct {
    char            label[HB_LABEL_MAX + 1];
    const char      *icon;                      /* UTF-8 glyph of the chosen icon, or NULL */
    char            *url;                       /* heap copy, valid, NULL when the setting is not a usable URL */
    hb_state_t      state;
    hb_cell_style_t style;
    int16_t         cell_h;                     /* the size set on the cell: LVGL only reports it after a layout pass */
    lv_obj_t        *cell;
    lv_obj_t        *icon_label;
    lv_obj_t        *text_label;
} hb_button_t;

typedef struct http_button_s {
    uint8_t         count;                      /* buttons drawn */
    uint32_t        generation;                 /* changes at each draw, rebuild and erase */
    bool            busy;                       /* a request is running (one at a time) */
    hb_button_t     button[HB_MAX_BUTTONS];
} http_button_t;

static http_button_t s_hb;

static void populate(widget_t *widget);

/* ------------------------------------------------------------------------------------------------ drawing */

/* A label made safe for a symbol font: LVGL gives a new label the text "Text", and the project's fonts cover few
 * glyphs and have themselves as fallback (lv_font_get_glyph_dsc() then loops for ever on a missing glyph). Giving a
 * font without letters to a label that still says "Text" freezes the LVGL task at once, so the text is emptied first. */
static lv_obj_t *hb_label_new(lv_obj_t *parent, const lv_font_t *font)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text_static(label, "");
    lv_obj_set_style_text_font(label, font, LV_PART_MAIN);
    return label;
}

#ifdef CONFIG_USE_GT911

static const lv_font_t *label_font(uint8_t px)
{
    return px >= 32 ? &roboto_bold_32 : (px >= 28 ? &roboto_bold_28 : &roboto_bold_22);
}

static const lv_font_t *icon_font(const hb_cell_style_t *style)
{
    if (style->compact)
        return &symbol_nerdfont_28;
    return style->icon_px >= 96 ? &symbol_nerdfont_96 : &symbol_nerdfont_48;
}

/* Where the icon and the label go in a cell (see hb_stack_layout()). The ink of a glyph is asked to LVGL. Only the
 * glyphs of the icon table (hb_icon_glyph(), sync, close) may be asked: a glyph the font lacks never returns, because
 * the project's fonts are their own fallback. The host render checks that every one of them is in every icon font. */
static bool glyph_ink(const lv_font_t *font, const char *glyph, int16_t *top, int16_t *height)
{
    lv_font_glyph_dsc_t dsc;
    if (!glyph || !glyph[0] || !lv_font_get_glyph_dsc(font, &dsc, hb_first_codepoint(glyph), 0))
        return false;
    *top = (int16_t)(font->line_height - font->base_line - (int16_t)dsc.box_h - dsc.ofs_y);
    *height = (int16_t)dsc.box_h;
    return true;
}

static void button_layout(hb_button_t *b)
{
    const bool icon_shown = !lv_obj_has_flag(b->icon_label, LV_OBJ_FLAG_HIDDEN);
    const bool text_shown = !lv_obj_has_flag(b->text_label, LV_OBJ_FLAG_HIDDEN);
    const int16_t border = lv_obj_get_style_border_width(b->cell, LV_PART_MAIN);
    const int16_t inner_h = (int16_t)(b->cell_h - 2 * border);
    const lv_font_t *ifont = lv_obj_get_style_text_font(b->icon_label, LV_PART_MAIN);
    const lv_font_t *lfont = lv_obj_get_style_text_font(b->text_label, LV_PART_MAIN);

    int16_t ink_top = 0, ink_h = 0;
    const bool has_ink = icon_shown && glyph_ink(ifont, lv_label_get_text(b->icon_label), &ink_top, &ink_h);

    int16_t icon_y = 0, label_y = 0;
    if (has_ink && text_shown)
    {
        const int16_t ascent = (int16_t)(lfont->line_height - lfont->base_line);
        const int16_t gap = hb_icon_label_gap(b->style.label_px);
        hb_stack_t st = hb_stack_layout(inner_h, ink_top, ink_h, gap, ascent);
        icon_y = st.icon_y;
        label_y = st.label_y;
    }
    else if (has_ink)                           /* the icon alone, centred */
        icon_y = (int16_t)((inner_h - ink_h) / 2 - ink_top);
    else                                        /* the label alone, its box centred */
        label_y = (int16_t)((inner_h - lfont->line_height) / 2);

    lv_obj_align(b->icon_label, LV_ALIGN_TOP_MID, 0, icon_y);
    lv_obj_align(b->text_label, LV_ALIGN_TOP_MID, 0, label_y);
}

/* Normal: 2 px frame, no fill. Sending: black fill, white content. Failed: 4 px frame, a cross and "Failed". */
static void button_apply_state(hb_button_t *b)
{
    const bool sending = (b->state == HB_STATE_SENDING);
    const bool failed = (b->state == HB_STATE_FAILED);
    const lv_color_t fg = sending ? lv_color_white() : lv_color_black();

    lv_obj_set_style_bg_opa(b->cell, sending ? LV_OPA_COVER : LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(b->cell, failed ? 4 : 2, LV_PART_MAIN);
    lv_obj_set_style_text_color(b->icon_label, fg, LV_PART_MAIN);
    lv_obj_set_style_text_color(b->text_label, fg, LV_PART_MAIN);

    const char *glyph = b->icon;
    const char *text = b->label;
    if (sending)
    {
        glyph = hb_glyph_sync();
        text = "Sending\xE2\x80\xA6";           /* "Sending…" */
    }
    else if (failed)
    {
        glyph = hb_glyph_close();
        text = "Failed";
    }

    if (glyph)
    {
        lv_label_set_text_static(b->icon_label, glyph);
        lv_obj_remove_flag(b->icon_label, LV_OBJ_FLAG_HIDDEN);
    }
    else
    {
        lv_obj_add_flag(b->icon_label, LV_OBJ_FLAG_HIDDEN);
    }

    /* A compact cell (under 96 px high) shows its label alone, or the state icon alone. */
    if (b->style.compact && (sending || failed))
    {
        lv_obj_add_flag(b->text_label, LV_OBJ_FLAG_HIDDEN);
    }
    else
    {
        lv_label_set_text(b->text_label, text);
        lv_obj_remove_flag(b->text_label, LV_OBJ_FLAG_HIDDEN);
    }

    /* Compact and normal: no icon at all, even when one was chosen. */
    if (b->style.compact && b->state == HB_STATE_NORMAL)
        lv_obj_add_flag(b->icon_label, LV_OBJ_FLAG_HIDDEN);

    button_layout(b);
}

static void on_click(lv_event_t *e);

static void button_create(lv_obj_t *box, uint8_t slot, const hb_rect_t *rect)
{
    hb_button_t *b = &s_hb.button[slot];

    b->style = hb_cell_style(rect->w, rect->h);
    b->cell_h = (int16_t)rect->h;
    b->state = HB_STATE_NORMAL;

    lv_obj_t *cell = lv_obj_create(box);
    lv_obj_remove_style_all(cell);
    lv_obj_set_pos(cell, rect->x, rect->y);
    lv_obj_set_size(cell, rect->w, rect->h);
    lv_obj_remove_flag(cell, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(cell, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(cell, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(cell, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(cell, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_border_color(cell, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_style_border_opa(cell, LV_OPA_COVER, LV_PART_MAIN);
    b->cell = cell;

    /* The icon above the label, the pair centred in the cell. */
    const lv_font_t *ifont = icon_font(&b->style);
    b->icon_label = hb_label_new(cell, ifont);
    lv_obj_set_size(b->icon_label, LV_SIZE_CONTENT, LV_SIZE_CONTENT);

    /* The label: one line, as wide as the cell minus 16 px, cut with "..." when it does not fit. */
    const lv_font_t *lfont = label_font(b->style.label_px);
    uint16_t label_w = rect->w > 16 ? rect->w - 16 : rect->w;
    b->text_label = hb_label_new(cell, lfont);
    lv_obj_set_style_text_align(b->text_label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_label_set_long_mode(b->text_label, LV_LABEL_LONG_DOT);
    lv_obj_set_size(b->text_label, label_w, lv_font_get_line_height(lfont));

    lv_obj_add_event_cb(cell, on_click, LV_EVENT_CLICKED, (void *)(uintptr_t)slot);
    button_apply_state(b);
}

#endif /* CONFIG_USE_GT911 */

/* A message in place of the buttons: an info icon, a title and a line of explanation. */
/* title_dx and hint_dx: the design places the ink of the first letter, not the box, so a letter with a wider or narrower
 * left bearing than "N" and "A" ("T") moves the text by a pixel (big layout only). */
static void draw_notice(lv_obj_t *box, uint16_t w, uint16_t h, const char *title, const char *hint_big, const char *hint_small,
                        int16_t title_dx, int16_t hint_dx)
{
    const bool small = (w < 300 || h < 160);
    const lv_font_t *ifont = small ? &symbol_nerdfont_28 : &symbol_nerdfont_48;
    const lv_font_t *tfont = small ? &roboto_bold_22 : &roboto_bold_28;
    const lv_font_t *hfont = small ? &roboto_reg_18 : &roboto_reg_22;
    const int16_t icon_px = small ? 32 : 48;
    const int16_t x = small ? 15 : 16;
    const int16_t y = small ? 18 : (int16_t)(h / 4);
    const int16_t gap = small ? 7 : 15;
    const int16_t avail = (int16_t)(w > 2 * x ? w - 2 * x : w);

    lv_obj_t *icon = hb_label_new(box, ifont);
    lv_obj_set_style_text_color(icon, lv_color_black(), LV_PART_MAIN);
    lv_label_set_text_static(icon, hb_glyph_info());
    lv_obj_set_pos(icon, 16, y);                 /* the design puts the icon at 16 in both sizes, the hint at 15 in the small one */

    lv_obj_t *head = hb_label_new(box, tfont);
    lv_obj_set_style_text_color(head, lv_color_black(), LV_PART_MAIN);
    lv_label_set_long_mode(head, LV_LABEL_LONG_DOT);
    lv_obj_set_size(head, avail - icon_px - gap > 0 ? avail - icon_px - gap : avail, lv_font_get_line_height(tfont));
    lv_label_set_text(head, title);
    lv_obj_set_pos(head, x + icon_px + gap + (small ? 0 : title_dx), y + (small ? 1 : 6));

    lv_obj_t *hint = hb_label_new(box, hfont);
    lv_obj_set_style_text_color(hint, lv_color_black(), LV_PART_MAIN);
    lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(hint, avail);
    lv_label_set_text(hint, small ? hint_small : hint_big);
    lv_obj_set_pos(hint, x + (small ? 0 : hint_dx), y + icon_px + (small ? 8 : 11));
}

static void free_urls(void)
{
    for (uint8_t i = 0; i < HB_MAX_BUTTONS; i++)
    {
        free(s_hb.button[i].url);
        memset(&s_hb.button[i], 0, sizeof(s_hb.button[i]));
    }
    s_hb.count = 0;
}

#ifdef CONFIG_USE_GT911
/* The text of a setting without the spaces around it; NULL when the setting is empty or missing. */
static const char *setting_trimmed(widget_t *widget, const char *key, char *out, size_t out_size)
{
    const char *value = widget_config_list_get_value(widget->config, key);
    if (!value)
        return NULL;
    while (*value == ' ' || *value == '\t')
        value++;
    size_t len = strlen(value);
    while (len > 0 && (value[len - 1] == ' ' || value[len - 1] == '\t' || value[len - 1] == '\r' || value[len - 1] == '\n'))
        len--;
    if (len == 0)
        return NULL;
    if (len >= out_size)
        len = out_size - 1;     /* too long to be valid anyway: https_url_is_valid() refuses it */
    memcpy(out, value, len);
    out[len] = '\0';
    return out;
}
#endif

/* Rebuilds the content of the box from the settings. LVGL lock held. */
static void populate(widget_t *widget)
{
    lv_obj_t *box = widget->lv_obj;

    lv_obj_clean(box);
    free_urls();
    s_hb.generation++;

#ifndef CONFIG_USE_GT911
    /* No touch panel on this board: the buttons could never be pressed. */
    ESP_LOGI(TAG, "no touch panel on this board (standard variant): showing the notice, no button");
    draw_notice(box, widget->width, widget->height, "Touch needed", "This board has no touch screen",
            "No touch screen", 1, -1);
    return;
#else
    uint8_t count = 0;
    for (uint8_t k = 1; k <= HB_MAX_BUTTONS; k++)
    {
        char key[12];
        char url[HTTPS_URL_MAX_LEN + 2];

        snprintf(key, sizeof(key), "url_%u", (unsigned)k);
        if (!setting_trimmed(widget, key, url, sizeof(url)))
            continue;                                   /* no URL: no button */

        hb_button_t *b = &s_hb.button[count];

        snprintf(key, sizeof(key), "label_%u", (unsigned)k);
        hb_label_clean(widget_config_list_get_value(widget->config, key), k, b->label, sizeof(b->label));

        snprintf(key, sizeof(key), "icon_%u", (unsigned)k);
        const char *icon_name = widget_config_list_get_value(widget->config, key);
        b->icon = hb_icon_glyph(icon_name);
        if (!b->icon && icon_name && icon_name[0] != '\0')
            ESP_LOGW(TAG, "button %u: unknown icon name, no icon (see the list in the setting's help)", (unsigned)k);

        if (https_url_is_valid(url))
        {
            b->url = strdup(url);
            if (!b->url)
                ESP_LOGE(TAG, "button %u: out of memory", (unsigned)k);
        }
        else
        {
            /* Kept as a button that fails at once: the user sees it and can fix the setting. Never log the URL. */
            ESP_LOGW(TAG, "button %u: the URL is not usable (not http:// or https://, a space or a character to encode, "
                    "or more than %d bytes)", (unsigned)k, HTTPS_URL_MAX_LEN);
        }
        count++;
    }

    uint8_t cols = 0, rows = 0;
    if (count == 0 || !hb_grid_choose(count, widget->width, widget->height, &cols, &rows))
    {
        draw_notice(box, widget->width, widget->height, "No buttons", "Add one in the app", "Set a URL in the app", 0, 0);
        return;
    }

    s_hb.count = count;
    for (uint8_t i = 0; i < count; i++)
    {
        hb_rect_t rect;
        if (hb_cell_rect(i, cols, rows, widget->width, widget->height, &rect))
            button_create(box, i, &rect);
    }
    ESP_LOGI(TAG, "%u button(s), grid %ux%u in %ux%u", (unsigned)count, (unsigned)cols, (unsigned)rows,
            (unsigned)widget->width, (unsigned)widget->height);
#endif
}

/* -------------------------------------------------------------------------------------------------- sending */

#ifdef CONFIG_USE_GT911

typedef struct {
    uint32_t    generation;
    uint8_t     slot;
    bool        wifi_held;                      /* the touch window offered the network and this press holds it (wifi_on_demand.h) */
    char        url[HTTPS_URL_MAX_LEN + 1];
} hb_job_t;

/* Shows the result and lets the next press through. Runs with no lock held; takes it. */
static void send_finish(const hb_job_t *job, bool ok)
{
    if (!lvgl_lock(-1))
        return;

    s_hb.busy = false;
    if (job->generation == s_hb.generation && job->slot < s_hb.count)
    {
        hb_button_t *b = &s_hb.button[job->slot];
        b->state = ok ? HB_STATE_NORMAL : HB_STATE_FAILED;
        button_apply_state(b);
    }
    lvgl_unlock();
}

static void send_task(void *arg)
{
    hb_job_t *job = (hb_job_t *)arg;
    char host[48] = "?";
    int status = -1;
    bool ok = false;
    const int64_t t0 = esp_timer_get_time();

    https_url_host(job->url, host, sizeof(host));

    /* Station not connected (a board woken for this press, a link that dropped): the connection is started by the
     * Wi-Fi code, this only waits for it. In a touch window (the board was woken by a touch) the press asked for it
     * in on_click(): the window brings the station up in its own task, and takes it down once this has let go. */
    EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group, WIFI_STA_CONNECTED_BIT, pdFALSE, pdFALSE,
            pdMS_TO_TICKS(HB_WIFI_WAIT_MS));
    if ((bits & WIFI_STA_CONNECTED_BIT) == 0)
    {
        ESP_LOGW(TAG, "button %u: no Wi-Fi after %d ms, nothing sent", (unsigned)job->slot + 1, HB_WIFI_WAIT_MS);
    }
    else
    {
        esp_err_t err = https_get_status(job->url, HB_REQUEST_TIMEOUT_MS, &status);
        ok = (err == ESP_OK) && hb_status_is_success(status);
        /* Host, method and status only: the path, the query and the user information can hold a token. */
        ESP_LOGI(TAG, "button %u: GET host=%s status=%d (%s) in %d ms, min free internal heap %u",
                (unsigned)job->slot + 1, host, status, esp_err_to_name(err),
                (int)((esp_timer_get_time() - t0) / 1000),
                (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    }

    /* Keep "Sending" on the display long enough to be seen (see HB_SENDING_MIN_MS). No lock is held here and
     * busy stays true, so a press during the wait is ignored. */
    uint32_t wait_ms = hb_sending_wait_ms((uint32_t)((esp_timer_get_time() - t0) / 1000));
    if (wait_ms > 0)
        vTaskDelay(pdMS_TO_TICKS(wait_ms));

    send_finish(job, ok);
    if (job->wifi_held)
        wifi_on_demand_release();       /* after the result is drawn: the touch window waits for it before it puts the display to sleep */
    free(job);
    vTaskDelete(NULL);
}

/* A press (touch released inside the button). Runs in the LVGL task, lock held. */
static void on_click(lv_event_t *e)
{
    uint8_t slot = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    if (slot >= s_hb.count)
        return;

    hb_button_t *b = &s_hb.button[slot];

    /* Never two requests at once, and a second press while one is going is ignored. */
    if (s_hb.busy || b->state == HB_STATE_SENDING)
        return;

    if (!b->url)
    {
        b->state = HB_STATE_FAILED;
        button_apply_state(b);
        return;
    }

    hb_job_t *job = malloc(sizeof(*job));
    if (!job)
    {
        b->state = HB_STATE_FAILED;
        button_apply_state(b);
        return;
    }
    job->generation = s_hb.generation;
    job->slot = slot;
    /* Here, in the press, and not in the sending task: a touch window that ends in between must find this press and wait for it. False
     * outside a touch window (nobody offers the network): everything goes as it did. */
    job->wifi_held = wifi_on_demand_acquire();
    strlcpy(job->url, b->url, sizeof(job->url));

    s_hb.busy = true;
    b->state = HB_STATE_SENDING;
    button_apply_state(b);

    if (xTaskCreate(send_task, "http_button", HB_SEND_STACK, job, HB_SEND_PRIORITY, NULL) != pdPASS)
    {
        ESP_LOGE(TAG, "button %u: no memory for the sending task", (unsigned)slot + 1);
        if (job->wifi_held)
            wifi_on_demand_release();
        free(job);
        s_hb.busy = false;
        b->state = HB_STATE_FAILED;
        button_apply_state(b);
    }
}

#endif /* CONFIG_USE_GT911 */

/* ------------------------------------------------------------------------------------------ widget interface */

esp_err_t widget_http_button_draw(lv_obj_t *screen)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_HTTP_BUTTON, &widget) != ESP_OK)
        return ESP_FAIL;

    lv_obj_t *box = lv_obj_create(screen);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, widget->pos_x, widget->pos_y);
    lv_obj_set_size(box, widget->width, widget->height);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(box, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(box, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(box, 0, LV_PART_MAIN);
    /* No frame on this widget for the first shipment (decision of 2026-12-10); a later update may add one with widget_frame_apply(). */

    widget->lv_obj = box;
    widget->child = &s_hb;
    populate(widget);
    return ESP_OK;
}

esp_err_t widget_http_button_erase(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_HTTP_BUTTON, &widget) != ESP_OK)
        return ESP_FAIL;

    if (widget->lv_obj)
        lv_obj_delete(widget->lv_obj);
    widget->lv_obj = NULL;
    widget->child = NULL;

    /* A request still running keeps its own copy of the URL and finds, at the end, that the buttons are gone. */
    free_urls();
    s_hb.generation++;
    return ESP_OK;
}

/* Geometry or settings changed: the buttons are built again. */
esp_err_t widget_http_button_update(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_HTTP_BUTTON, &widget) != ESP_OK)
        return ESP_FAIL;
    if (widget->lv_obj == NULL)
        return ESP_OK;

    lv_obj_set_size(widget->lv_obj, widget->width, widget->height);
    lv_obj_set_pos(widget->lv_obj, widget->pos_x, widget->pos_y);
    populate(widget);
    return ESP_OK;
}

/* Nothing to fetch: the widget only reacts to a press. */
esp_err_t widget_http_button_update_data(void)
{
    return ESP_OK;
}
