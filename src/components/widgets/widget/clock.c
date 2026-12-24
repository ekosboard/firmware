#include "widget/clock.h"
#include "clock_model.h"
#include "time_format.h"
#include "widget_align.h"
#include "widget.h"
#include "widget_frame.h"
#include "widget_autogen.h"
#include "font.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

/*
 * Clock widget: the date in a header, a 2 px rule, then the time in large digits, like the headers of the other widgets.
 * Three classes (S 200x120, M 280x160, L 360x240), the largest one whose reference size fits in the box; everything is
 * anchored to the top-left corner of the widget (the date of class M and the "AM" / "PM" of the header to the right
 * edge), nothing is scaled. Style "block" is white on black.
 *
 * Setting "show_date" (default "true"): "false" leaves the time alone, without header nor rule, centred in the box, in
 * height and in width.
 *
 * Two halves, so that the look can change without touching the logic:
 *   - DATA   : clock_model.c (what to show as strings, and where), the settings and the system time, in
 *              clock_refresh();
 *   - DRAWING: clock_build() (objects), clock_apply() (fonts, positions, strings, colours). Nothing else in this file
 *              knows how the clock looks.
 *
 * Without a real time (the Wi-Fi was never joined since power-up) the widget shows "--:--" and "Time not synced",
 * with or without the date, never a made-up time.
 *
 * 24 h or 12 h (time_format.h, the setting of the board). In 12 h the digits have no leading zero and "AM" / "PM" is a
 * label of its own: in the header, flush with the right edge and on the baseline of its line (the weekday of L, the
 * date of M and S), or under the digits when the date is hidden. Beside the digits there is no room for it at the
 * smallest box of a class (20 px left).
 *
 * Updates land on the minute marks of the interval (see widget_align.h and widget_schedule.c). The interval
 * is the standard setting of every widget: 5m by default, 1m at the lowest.
 */

static const char *TAG = "WIDGET_CLOCK";

/* ───────────────────────── DRAWING ───────────────────────── */

#define SEL     (LV_PART_MAIN | LV_STATE_DEFAULT)

static const lv_font_t *clock_font(int px, bool bold)
{
    switch (px)
    {
    case 18:    return &roboto_bold_18;
    case 22:    return bold ? &roboto_bold_22 : &roboto_reg_22;
    case 24:    return bold ? &roboto_bold_24 : &roboto_reg_24;
    case 28:    return &roboto_reg_28;
    case 32:    return &roboto_bold_32;
    case 48:    return &roboto_bold_48;
    case 64:    return &roboto_bold_64;
    case 96:    return &roboto_bold_96;
    default:    return &roboto_bold_128;
    }
}

static void clock_set_text(lv_obj_t *label, const char *text)
{
    if (strcmp(lv_label_get_text(label), text) != 0)
        lv_label_set_text(label, text);
}

static void clock_set_hidden(lv_obj_t *obj, bool hidden)
{
    if (hidden)
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

/* Font, position and visibility of one label of the layout. */
static void clock_place(lv_obj_t *label, const clock_text_t *t)
{
    clock_set_hidden(label, !t->show);
    if (!t->show)
        return;

    lv_obj_set_style_text_font(label, clock_font(t->px, t->bold), SEL);
    if (t->centred)     /* an alignment, not a position: LVGL centres again when the text changes */
        lv_obj_align(label, LV_ALIGN_TOP_MID, t->x, t->y);
    else if (t->from_right)
        lv_obj_align(label, LV_ALIGN_TOP_RIGHT, -t->x, t->y);
    else
        lv_obj_align(label, LV_ALIGN_TOP_LEFT, t->x, t->y);
}

static lv_obj_t *clock_new_label(lv_obj_t *parent)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, "");
    return label;
}

static void clock_build(lv_obj_t *screen, widget_t *widget, clock_widget_t *child)
{
    memset(child, 0, sizeof(*child));

    widget->lv_obj = lv_obj_create(screen);
    widget->child = child;

    /* a plain box: no border, no radius, no padding, not scrollable (design, common rules) */
    lv_obj_remove_style_all(widget->lv_obj);
    lv_obj_remove_flag(widget->lv_obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(widget->lv_obj, widget->pos_x, widget->pos_y);
    lv_obj_set_size(widget->lv_obj, widget->width, widget->height);
    widget_frame_apply(widget->lv_obj, widget->width, widget->height);   /* bottom and right frame, inside the box */

    child->rule = lv_obj_create(widget->lv_obj);
    lv_obj_remove_style_all(child->rule);
    lv_obj_set_style_bg_opa(child->rule, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);

    child->time_label = clock_new_label(widget->lv_obj);
    child->weekday_label = clock_new_label(widget->lv_obj);
    child->date_label = clock_new_label(widget->lv_obj);
    child->ampm_label = clock_new_label(widget->lv_obj);
}

/* Colours, class, positions, fonts and strings. Under the LVGL lock. */
static void clock_apply(widget_t *widget, clock_widget_t *child, const clock_view_t *view, bool block, bool show_date)
{
    lv_color_t ink = block ? lv_color_white() : lv_color_black();

    lv_obj_set_style_bg_color(widget->lv_obj, lv_color_black(), SEL);
    lv_obj_set_style_bg_opa(widget->lv_obj, block ? LV_OPA_COVER : LV_OPA_TRANSP, SEL);
    lv_obj_set_style_text_color(widget->lv_obj, ink, SEL);   /* the labels inherit it */
    lv_obj_set_style_bg_color(child->rule, ink, SEL);

    const clock_class_t cls = clock_model_class(widget->width, widget->height);
    const char *date = (cls == CLOCK_CLASS_S) ? view->date_s : (cls == CLOCK_CLASS_M) ? view->date_m : view->date_l;

    /* "AM" / "PM" is measured: class M moves the date to leave it room */
    int ampm_w = 0;
    if (view->valid && view->ampm[0] != '\0')
        ampm_w = lv_text_get_width(view->ampm, strlen(view->ampm),
                                   clock_font(clock_model_ampm_px(cls, show_date), true), 0);

    clock_layout_t l;
    const int frame = widget_frame_wanted(widget->width, widget->height) ? WIDGET_FRAME_WIDTH : 0;
    clock_model_layout(widget->width, widget->height, frame, show_date, view->valid, ampm_w, &l);

    clock_set_text(child->time_label, view->time);
    clock_set_text(child->weekday_label, view->weekday);
    clock_set_text(child->date_label, date);
    clock_set_text(child->ampm_label, view->ampm);

    clock_place(child->time_label, &l.time);
    clock_place(child->weekday_label, &l.weekday);
    clock_place(child->date_label, &l.date);
    clock_place(child->ampm_label, &l.ampm);

    clock_set_hidden(child->rule, !l.has_rule);
    if (l.has_rule)
    {
        lv_obj_set_size(child->rule, l.rule_w, l.rule_h);
        lv_obj_align(child->rule, LV_ALIGN_TOP_LEFT, l.rule_x, l.rule_y);
    }
}

/* ───────────────────────── DATA ───────────────────────── */

/* Reads the settings and the system time, then shows them. Under the LVGL lock, widget drawn. */
static esp_err_t clock_refresh(widget_t *widget, clock_widget_t *child)
{
    static char s_refused[9];       /* last refused value, so that the log gets one line per bad value */

    const char *value = widget_config_list_get_value(widget->config, CLOCK_STYLE_KEY);
    bool block = false;
    if (!clock_model_parse_style(value, &block))
    {
        if (strncmp(s_refused, value, sizeof(s_refused) - 1) != 0)
        {
            ESP_LOGW(TAG, "style '%.8s' is not paper or block: using paper", value);
            snprintf(s_refused, sizeof(s_refused), "%.8s", value);
        }
    }
    else
    {
        s_refused[0] = '\0';
    }

    const bool show_date = clock_model_parse_show_date(widget_config_list_get_value(widget->config, CLOCK_SHOW_DATE_KEY));

    /* The screen shows the time once the e-paper refresh is over: a few seconds after this call. */
    bool synced = widget_schedule_time_is_synced();
    time_t shown = widget_schedule_display_time();
    struct tm local;
    localtime_r(&shown, &local);

    clock_view_t view;
    clock_model_build(&view, synced, &local, time_format_current());

    clock_apply(widget, child, &view, block, show_date);

    if (!view.valid)
        ESP_LOGW(TAG, "no time yet (the clock was not set): showing \"no data\"");
    else
        ESP_LOGI(TAG, "showing %s%s%s (style %s)", view.time, view.ampm[0] ? " " : "", view.ampm, block ? "block" : "paper");

    return view.valid ? ESP_OK : ESP_ERR_INVALID_STATE;
}

/* ───────────────────────── WIDGET API ───────────────────────── */

esp_err_t widget_clock_draw(lv_obj_t *screen)
{
    static clock_widget_t s_child;

    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_CLOCK, &widget) != ESP_OK)
        return ESP_FAIL;

    clock_build(screen, widget, &s_child);
    clock_refresh(widget, &s_child);    /* the first image already shows the time (or "no data") */
    return ESP_OK;
}

esp_err_t widget_clock_erase(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_CLOCK, &widget) != ESP_OK)
        return ESP_FAIL;

    if (widget->lv_obj != NULL)
        lv_obj_delete(widget->lv_obj);
    widget->lv_obj = NULL;
    widget->child = NULL;
    return ESP_OK;
}

esp_err_t widget_clock_update(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_CLOCK, &widget) != ESP_OK)
        return ESP_FAIL;
    if (widget->lv_obj == NULL || widget->child == NULL)
        return ESP_FAIL;

    lv_obj_set_size(widget->lv_obj, widget->width, widget->height);
    lv_obj_set_pos(widget->lv_obj, widget->pos_x, widget->pos_y);
    widget_frame_apply(widget->lv_obj, widget->width, widget->height);   /* the size may have crossed the limit */
    clock_refresh(widget, (clock_widget_t *)widget->child);     /* new size, style or setting */
    return ESP_OK;
}

esp_err_t widget_clock_update_data(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_CLOCK, &widget) != ESP_OK)
        return ESP_FAIL;
    if (widget->lv_obj == NULL || widget->child == NULL)
        return ESP_FAIL;

    return clock_refresh(widget, (clock_widget_t *)widget->child);
}
