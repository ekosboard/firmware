#include "widget/battery_display.h"
#include "battery_display_model.h"
#include "side_bar_model.h"
#include "data_provider.h"
#include "provider_manager.h"
#include "font.h"
#include "widget.h"
#include "widget_frame.h"
#include "widget_config_list.h"
#include "core/lv_obj.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>

/*
 * battery_display (design SPEC 8.6): a battery icon and the charge in percent, in three layouts chosen from the size of the
 * box (battery_display_model.h), and optionally the voltage (template setting `show_voltage`). Under 15 % the whole box is
 * drawn in inverse video. The data come from the on-board ADC, through the `battery` provider: no network.
 *
 * Every position and every choice is made by battery_display_model.c, which the host tests check against the images of the
 * design; this file only applies them. Three labels and one plain object, all created at the first draw: what a layout
 * does not use is hidden, so nothing is allocated when the size or the setting changes.
 */

static const char *TAG = "WIDGET_BATTERY_DISPLAY";
static void widget_battery_display_build(lv_obj_t *screen, widget_t *widget);

#define SEL     (LV_PART_MAIN | LV_STATE_DEFAULT)

esp_err_t widget_battery_display_draw(lv_obj_t *screen)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_BATTERY_DISPLAY, &widget) != ESP_OK)
        return ESP_FAIL;

    widget_battery_display_build(screen, widget);
    return ESP_OK;
}

esp_err_t widget_battery_display_erase(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_BATTERY_DISPLAY, &widget) != ESP_OK)
        return ESP_FAIL;

    /* The object goes with its children: nothing may keep a pointer to them, or the next data update writes in freed memory. */
    if (widget->lv_obj != NULL)
        lv_obj_delete(widget->lv_obj);
    widget->lv_obj = NULL;
    widget->child = NULL;
    return ESP_OK;
}

/* ─────────────────────────────────────────────────────────────────────────────
 *  Applying the model to the LVGL objects
 * ───────────────────────────────────────────────────────────────────────────── */

static const lv_font_t *icon_font(int px)
{
    return px == 48 ? &symbol_nerdfont_48 : (px == 32 ? &symbol_nerdfont_32 : &symbol_nerdfont_24);
}

static const lv_font_t *pct_font(int px)
{
    return px == 64 ? &roboto_bold_64 : (px == 32 ? &roboto_bold_32 : &roboto_bold_24);
}

static const lv_font_t *volt_font(int px)
{
    return px == 24 ? &roboto_reg_24 : &roboto_reg_22;
}

/* A text is written only when it changed: the same text again would invalidate the label for nothing (a flush of the e-paper). */
static void label_set_text(lv_obj_t *label, const char *text)
{
    const char *now = lv_label_get_text(label);

    if (now == NULL || strcmp(now, text) != 0)
        lv_label_set_text(label, text);
}

static void label_apply(lv_obj_t *label, const char *text, const lv_font_t *font, lv_color_t ink, int x, int y)
{
    lv_obj_set_style_text_font(label, font, SEL);
    lv_obj_set_style_text_color(label, ink, SEL);
    label_set_text(label, text);
    lv_obj_set_pos(label, x, y);
}

static void set_hidden(lv_obj_t *obj, bool hidden)
{
    if (hidden)
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

/* Lays the objects out for the size of the box and the setting, and paints what the view says. Under the LVGL lock. Called by the
 * draw, by the update (the size changed: the class may change) and by the data update (a new reading, or a new setting). */
static void battery_display_apply(widget_t *widget, battery_display_t *c)
{
    const bool show_voltage = battery_display_show_voltage(widget_config_list_get_value(widget->config, "show_voltage"));
    const int frame = widget_frame_wanted(widget->width, widget->height) ? WIDGET_FRAME_WIDTH : 0;
    battery_display_layout_t l;
    char glyph[5];

    battery_display_layout(widget->width, widget->height, frame, show_voltage, &l);

    const battery_display_view_t *v = &c->view;
    const lv_color_t ink = v->inverted ? lv_color_white() : lv_color_black();

    /* Inverse video covers the whole box, frame included (black on black: nothing to do for the frame). */
    lv_obj_set_style_bg_color(widget->lv_obj, lv_color_black(), SEL);
    lv_obj_set_style_bg_opa(widget->lv_obj, v->inverted ? LV_OPA_COVER : LV_OPA_TRANSP, SEL);

    side_bar_utf8(v->glyph, glyph);
    label_apply(c->icon_label, glyph, icon_font(l.icon_px), ink, l.icon_x, l.icon_y);
    label_apply(c->pct_label, v->pct, pct_font(l.pct_px), ink, l.pct_x, l.pct_y);

    set_hidden(c->voltage_label, !l.has_volt);
    if (l.has_volt)
        label_apply(c->voltage_label, v->volt, volt_font(l.volt_px), ink, l.volt_x, l.volt_y);
    else
        label_set_text(c->voltage_label, v->volt);      /* hidden, but never left on LVGL's default "Text" */

    set_hidden(c->rule, !l.has_rule);
    if (l.has_rule)
    {
        lv_obj_set_pos(c->rule, l.rule_x, l.rule_y);
        lv_obj_set_size(c->rule, l.rule_w, l.rule_h);
        lv_obj_set_style_bg_color(c->rule, ink, SEL);
    }
}

esp_err_t widget_battery_display_update(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_BATTERY_DISPLAY, &widget) != ESP_OK)
        return ESP_FAIL;

    battery_display_t *c = (battery_display_t *)widget->child;
    if (widget->lv_obj == NULL || c == NULL)
        return ESP_FAIL;

    lv_obj_set_size(widget->lv_obj, widget->width, widget->height);
    lv_obj_set_pos(widget->lv_obj, widget->pos_x, widget->pos_y);
    widget_frame_apply(widget->lv_obj, widget->width, widget->height);   /* the size may have crossed the limit */
    battery_display_apply(widget, c);                                    /* and the class of layout with it */
    return ESP_OK;
}

esp_err_t widget_battery_display_update_data(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_BATTERY_DISPLAY, &widget) != ESP_OK)
        return ESP_FAIL;

    battery_display_t *c = (battery_display_t *)widget->child;
    if (c == NULL)
        return ESP_FAIL;

    // Récupère le nom du provider depuis la config (avec fallback sur "battery")
    const char *source = widget_config_list_get_value(widget->config, "data_source");
    if (source == NULL)
        source = "battery";

    const provider_data_t *data = NULL;
    battery_display_reading_t reading = BATTERY_DISPLAY_READING_NONE;
    float pct = 0.0f;
    float voltage = 0.0f;
    bool volt_known = false;
    esp_err_t result = ESP_FAIL;

    esp_err_t err = provider_get(source, &data);
    if (err != ESP_OK || data == NULL)
    {
        ESP_LOGW(TAG, "Provider \"%s\" not found", source);
    }
    else if (data->status != PROVIDER_STATUS_OK)
    {
        // Provider en erreur — affichage dégradé
        ESP_LOGW(TAG, "Provider \"%s\" status=%d", source, data->status);
        reading = BATTERY_DISPLAY_READING_ERROR;
    }
    else if (provider_data_get_float(data, "battery_pct", &pct) != ESP_OK)
    {
        /* An answer with no percentage is no measurement: "--%", never a made-up 0 %. */
        ESP_LOGW(TAG, "Provider \"%s\" has no battery_pct", source);
    }
    else
    {
        volt_known = provider_data_get_float(data, "battery_voltage", &voltage) == ESP_OK;
        reading = BATTERY_DISPLAY_READING_OK;
        result = ESP_OK;
        ESP_LOGI(TAG, "Battery: %.1f%% | %.3fV", pct, voltage);
    }

    battery_display_view(reading, pct, volt_known, voltage, &c->view);
    battery_display_apply(widget, c);
    return result;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Construction LVGL
// ─────────────────────────────────────────────────────────────────────────────

static lv_obj_t *label_create(lv_obj_t *parent)
{
    lv_obj_t *label = lv_label_create(parent);

    lv_obj_set_style_pad_all(label, 0, SEL);
    lv_obj_set_style_bg_opa(label, LV_OPA_TRANSP, SEL);
    lv_obj_set_style_border_width(label, 0, SEL);
    return label;
}

static void widget_battery_display_build(lv_obj_t *screen, widget_t *widget)
{
    static battery_display_t s_child;

    memset(&s_child, 0, sizeof(s_child));

    widget->lv_obj = lv_obj_create(screen);
    widget->child  = &s_child;

    lv_obj_set_pos(widget->lv_obj, widget->pos_x, widget->pos_y);
    lv_obj_set_size(widget->lv_obj, widget->width, widget->height);
    lv_obj_remove_flag(widget->lv_obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(widget->lv_obj, LV_OPA_TRANSP, SEL);
    lv_obj_set_style_radius(widget->lv_obj, 0, SEL);
    lv_obj_set_style_border_width(widget->lv_obj, 0, SEL);   /* no border of the theme: the padding is the content area */
    lv_obj_set_style_pad_all(widget->lv_obj, 0, SEL);        /* the elements are placed from the corner of the box */
    widget_frame_apply(widget->lv_obj, widget->width, widget->height);   /* bottom and right frame, inside the box */

    s_child.icon_label    = label_create(widget->lv_obj);
    s_child.pct_label     = label_create(widget->lv_obj);
    s_child.voltage_label = label_create(widget->lv_obj);

    s_child.rule = lv_obj_create(widget->lv_obj);
    lv_obj_remove_flag(s_child.rule, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(s_child.rule, LV_OPA_COVER, SEL);
    lv_obj_set_style_radius(s_child.rule, 0, SEL);
    lv_obj_set_style_border_width(s_child.rule, 0, SEL);
    lv_obj_set_style_pad_all(s_child.rule, 0, SEL);

    /* Nothing is known yet: "--%", "--V" and the empty battery, until the first data update. */
    battery_display_view(BATTERY_DISPLAY_READING_NONE, 0.0f, false, 0.0f, &s_child.view);
    battery_display_apply(widget, &s_child);
}
