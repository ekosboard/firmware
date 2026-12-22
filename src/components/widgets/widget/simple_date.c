#include "widget/simple_date.h"
#include "simple_date_model.h"
#include "core/lv_obj.h"
#include "font.h"
#include "widget.h"
#include "widget_frame.h"
#include <string.h>
#include <time.h>

/*
 * simple_date (design SPEC 8.5): the day of the week and the day of the month in large Roboto Bold, a 2 px rule between the two,
 * in two layouts chosen from the size of the box (simple_date_model.h). Fully local: the text comes from the clock of the board.
 *
 * Every position and every choice is made by simple_date_model.c, which the host tests check against the images of the design;
 * this file only applies them. Two labels and one plain object, all created at the first draw. The text is the date of NOW each
 * time the objects are laid out (draw, resize, data update), so a widget that is drawn between two data updates (a screen change
 * in the middle of the day, the update window is one hour a night) shows the right date at once.
 */

static void widget_simple_date_build(lv_obj_t *screen, widget_t *widget);

#define SEL     (LV_PART_MAIN | LV_STATE_DEFAULT)

esp_err_t widget_simple_date_draw(lv_obj_t *screen)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_SIMPLE_DATE, &widget) != ESP_OK)
        return ESP_FAIL;

    widget_simple_date_build(screen, widget);
    return ESP_OK;
}

esp_err_t widget_simple_date_erase(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_SIMPLE_DATE, &widget) != ESP_OK)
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

static const lv_font_t *weekday_font(int px)
{
    return px == 28 ? &roboto_bold_28 : &roboto_bold_24;
}

static const lv_font_t *day_font(int px)
{
    return px == 128 ? &roboto_bold_128 : &roboto_bold_96;
}

/* A text is written only when it changed: the same text again would invalidate the label for nothing (a flush of the e-paper). */
static void label_set_text(lv_obj_t *label, const char *text)
{
    const char *now = lv_label_get_text(label);

    if (now == NULL || strcmp(now, text) != 0)
        lv_label_set_text(label, text);
}

/* Lays the objects out for the size of the box and writes the date of this moment. Under the LVGL lock. Called by the draw, by the
 * update (the size changed: the class may change) and by the data update (a new day). LVGL invalidates an object each time a style is set,
 * even to the value it has: the layout is written only when it differs from the one in place, and the text only when it changed, so that
 * an update with nothing new sends nothing to the e-paper. */
static void simple_date_apply(widget_t *widget, simple_date_t *c)
{
    simple_date_view_t v;
    simple_date_layout_t l;

    simple_date_view(time(NULL), &v);
    simple_date_layout(widget->width, widget->height, !v.has_data, &l);

    if (!c->laid_out || memcmp(&c->layout, &l, sizeof(l)) != 0)
    {
        lv_obj_set_style_text_font(c->day_of_week_label, weekday_font(l.weekday_px), SEL);
        lv_obj_set_pos(c->day_of_week_label, l.weekday_x, l.weekday_y);
        lv_obj_set_style_text_font(c->day_of_month_label, day_font(l.day_px), SEL);
        lv_obj_set_pos(c->day_of_month_label, l.day_x, l.day_y);
        lv_obj_set_pos(c->rule, l.rule_x, l.rule_y);
        lv_obj_set_size(c->rule, l.rule_w, l.rule_h);
        c->layout = l;
        c->laid_out = true;
    }

    label_set_text(c->day_of_week_label, v.weekday);
    label_set_text(c->day_of_month_label, v.day);
}

esp_err_t widget_simple_date_update(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_SIMPLE_DATE, &widget) != ESP_OK)
        return ESP_FAIL;

    simple_date_t *c = (simple_date_t *)widget->child;
    if (widget->lv_obj == NULL || c == NULL)
        return ESP_FAIL;

    lv_obj_set_size(widget->lv_obj, widget->width, widget->height);
    lv_obj_set_pos(widget->lv_obj, widget->pos_x, widget->pos_y);
    widget_frame_apply(widget->lv_obj, widget->width, widget->height);   /* the size may have crossed the limit */
    simple_date_apply(widget, c);                                        /* and the class of layout with it */
    return ESP_OK;
}

esp_err_t widget_simple_date_update_data(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_SIMPLE_DATE, &widget) != ESP_OK)
        return ESP_FAIL;

    simple_date_t *c = (simple_date_t *)widget->child;
    if (widget->lv_obj == NULL || c == NULL)
        return ESP_FAIL;

    /* Always ESP_OK once drawn, with a date or with the dashes of a clock that was never set: the date is local, there is nothing to
     * retry, and the update manager has always read it this way (its schedule is the template's: once a day, 00:00 to 01:00). */
    simple_date_apply(widget, c);
    return ESP_OK;
}

/* ─────────────────────────────────────────────────────────────────────────────
 *  LVGL construction
 * ───────────────────────────────────────────────────────────────────────────── */

static lv_obj_t *label_create(lv_obj_t *parent)
{
    lv_obj_t *label = lv_label_create(parent);

    lv_obj_set_style_text_color(label, lv_color_black(), SEL);
    lv_obj_set_style_pad_all(label, 0, SEL);
    lv_obj_set_style_bg_opa(label, LV_OPA_TRANSP, SEL);
    lv_obj_set_style_border_width(label, 0, SEL);
    return label;
}

static void widget_simple_date_build(lv_obj_t *screen, widget_t *widget)
{
    static simple_date_t s_child;

    memset(&s_child, 0, sizeof(s_child));

    widget->lv_obj = lv_obj_create(screen);
    widget->child  = &s_child;

    lv_obj_set_pos(widget->lv_obj, widget->pos_x, widget->pos_y);
    lv_obj_set_size(widget->lv_obj, widget->width, widget->height);
    lv_obj_remove_flag(widget->lv_obj, LV_OBJ_FLAG_SCROLLABLE);   /* the big digits' label box reaches past the bottom edge of the box */
    lv_obj_set_style_bg_opa(widget->lv_obj, LV_OPA_TRANSP, SEL);
    lv_obj_set_style_radius(widget->lv_obj, 0, SEL);
    lv_obj_set_style_border_width(widget->lv_obj, 0, SEL);   /* no border of the theme, and no padding: the elements are placed from the corner */
    lv_obj_set_style_pad_all(widget->lv_obj, 0, SEL);
    widget_frame_apply(widget->lv_obj, widget->width, widget->height);   /* bottom and right frame, inside the box */

    s_child.day_of_week_label  = label_create(widget->lv_obj);
    s_child.day_of_month_label = label_create(widget->lv_obj);

    s_child.rule = lv_obj_create(widget->lv_obj);
    lv_obj_remove_flag(s_child.rule, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(s_child.rule, lv_color_black(), SEL);
    lv_obj_set_style_bg_opa(s_child.rule, LV_OPA_COVER, SEL);
    lv_obj_set_style_radius(s_child.rule, 0, SEL);
    lv_obj_set_style_border_width(s_child.rule, 0, SEL);
    lv_obj_set_style_pad_all(s_child.rule, 0, SEL);

    /* The date of now (or the dashes of a clock that was never set): never LVGL's default "Text", never a made-up date. */
    simple_date_apply(widget, &s_child);
}
