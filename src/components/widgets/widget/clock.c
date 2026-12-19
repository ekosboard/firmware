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
 * Clock widget: the time in large digits, with the day and the date. Layout and positions follow the design
 * (design/SPEC.md 8.1, design/round4/elements.json): three classes (S 200x120, M 280x160, L 360x240), the
 * largest one whose reference size fits in the box; everything is anchored to the top-left corner of the
 * widget (the date of class M to the right edge), nothing is scaled. Style "block" is white on black.
 *
 * Two halves, so that the look can change without touching the logic:
 *   - DATA   : clock_model.c (what to show, as strings), the setting and the system time, in clock_refresh();
 *   - DRAWING: clock_build() (objects), clock_apply() (class, positions, fonts, strings, colours). Nothing
 *              else in this file knows how the clock looks.
 *
 * Without a real time (the Wi-Fi was never joined since power-up) the widget shows "--:--" and
 * "Time not synced", never a made-up time.
 *
 * 24 h or 12 h (time_format.h, the setting of the board). In 12 h the digits have no leading zero and "AM" / "PM" is a
 * label of its own on the bottom line (the weekday line of L, the date line of M and S), flush with the right edge and
 * on the baseline of that line (bold 32 in L, 18 in M, 22 in S; M is the tightest: "Wednesday", "31 May" and "AM" leave 11 px
 * between the weekday and the date at 280 px, with 24 px it would be 2): beside the digits there is no room for it at the smallest box of a class (20 px left).
 * Nothing else moves in 24 h: the label is hidden and every other position is the one of the design.
 *
 * Updates land on the minute marks of the interval (see widget_align.h and widget_schedule.c). The interval
 * is the standard setting of every widget: 5m by default, 1m at the lowest.
 */

static const char *TAG = "WIDGET_CLOCK";

/* ───────────────────────── DRAWING ───────────────────────── */

#define RULE_H                  2
#define AMPM_GAP                8       /* class M: between the date and the AM/PM that follows it */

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

/* x is the left edge, or the distance from the right edge of the box when from_right. */
static void clock_place(lv_obj_t *label, const lv_font_t *font, bool from_right, int32_t x, int32_t y)
{
    lv_obj_set_style_text_font(label, font, LV_PART_MAIN | LV_STATE_DEFAULT);
    if (from_right)
        lv_obj_align(label, LV_ALIGN_TOP_RIGHT, -x, y);
    else
        lv_obj_align(label, LV_ALIGN_TOP_LEFT, x, y);
}

/* The distance from the top of a line of this font to its baseline. */
static int32_t clock_ascent(const lv_font_t *font)
{
    return font->line_height - font->base_line;
}

/* The AM/PM label: its own font, flush with the right edge (x from it), its baseline on the one of the line of
 * ref_font whose top is ref_y. Returns its width, for the label that has to leave room for it. */
static int32_t clock_place_ampm(lv_obj_t *label, const lv_font_t *font, int32_t x, const lv_font_t *ref_font, int32_t ref_y)
{
    clock_place(label, font, true, x, ref_y + clock_ascent(ref_font) - clock_ascent(font));
    return lv_text_get_width(lv_label_get_text(label), strlen(lv_label_get_text(label)), font, 0);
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
static void clock_apply(widget_t *widget, clock_widget_t *child, const clock_view_t *view, bool block)
{
    lv_color_t ink = block ? lv_color_white() : lv_color_black();

    lv_obj_set_style_bg_color(widget->lv_obj, lv_color_black(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(widget->lv_obj, block ? LV_OPA_COVER : LV_OPA_TRANSP, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(widget->lv_obj, ink, LV_PART_MAIN | LV_STATE_DEFAULT);   /* the labels inherit it */
    lv_obj_set_style_bg_color(child->rule, ink, LV_PART_MAIN | LV_STATE_DEFAULT);

    int32_t box_w = widget->width;
    clock_class_t cls = clock_model_class(widget->width, widget->height);
    const char *date = (cls == CLOCK_CLASS_S) ? view->date_s : (cls == CLOCK_CLASS_M) ? view->date_m : view->date_l;

    clock_set_text(child->time_label, view->time);
    clock_set_text(child->weekday_label, view->weekday);
    clock_set_text(child->date_label, date);
    clock_set_text(child->ampm_label, view->ampm);
    const bool ampm = view->valid && view->ampm[0] != '\0';
    clock_set_hidden(child->ampm_label, !ampm);
    clock_set_hidden(child->weekday_label, cls == CLOCK_CLASS_S || !view->valid);
    clock_set_hidden(child->rule, cls == CLOCK_CLASS_S);
    lv_obj_set_size(child->rule, box_w - 32, RULE_H);     /* 16 px from the left and the right edges */

    switch (cls)
    {
    case CLOCK_CLASS_S:
        clock_place(child->time_label, &roboto_bold_64, false, 13, 7);
        clock_place(child->date_label, &roboto_reg_22, false, 15, 79);
        if (ampm)
            clock_place_ampm(child->ampm_label, &roboto_bold_22, 15, &roboto_reg_22, 79);
        break;

    case CLOCK_CLASS_M:
        clock_place(child->time_label, &roboto_bold_96, false, 12, -5);
        lv_obj_align(child->rule, LV_ALIGN_TOP_LEFT, 16, 106);
        clock_place(child->weekday_label, &roboto_bold_24, false, 15, 118);
        if (view->valid)
        {
            int32_t date_x = 15;                                                /* stuck to the right edge */
            if (ampm)       /* AM/PM takes the right edge, the date moves left of it */
                date_x += clock_place_ampm(child->ampm_label, &roboto_bold_18, 15, &roboto_bold_24, 118) + AMPM_GAP;
            clock_place(child->date_label, &roboto_reg_24, true, date_x, 118);
        }
        else
            clock_place(child->date_label, &roboto_reg_24, false, 16, 118);
        break;

    case CLOCK_CLASS_L:
        clock_place(child->time_label, &roboto_bold_128, false, 10, -11);
        lv_obj_align(child->rule, LV_ALIGN_TOP_LEFT, 16, 128);
        clock_place(child->weekday_label, &roboto_bold_48, false, 16, 134);
        if (ampm)
            clock_place_ampm(child->ampm_label, &roboto_bold_32, 16, &roboto_bold_48, 134);
        if (view->valid)
            clock_place(child->date_label, &roboto_reg_24, false, 15, 195);
        else
            clock_place(child->date_label, &roboto_reg_28, false, 16, 154);
        break;
    }
}

/* ───────────────────────── DATA ───────────────────────── */

/* Reads the setting and the system time, then shows them. Under the LVGL lock, widget drawn. */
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

    /* The screen shows the time once the e-paper refresh is over: a few seconds after this call. */
    bool synced = widget_schedule_time_is_synced();
    time_t shown = widget_schedule_display_time();
    struct tm local;
    localtime_r(&shown, &local);

    clock_view_t view;
    clock_model_build(&view, synced, &local, time_format_current());

    clock_apply(widget, child, &view, block);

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
    clock_refresh(widget, (clock_widget_t *)widget->child);     /* new size or new style */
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
