#include "widget/stock_chart.h"
#include "stock_chart_model.h"
#include "stock_chart_source.h"
#include "core/lv_obj.h"
#include "core/lv_obj_event.h"
#include "draw/lv_draw.h"
#include "draw/lv_draw_private.h"
#include "esp_err.h"
#include "esp_log.h"
#include "font/lv_font.h"
#include "font.h"
#include "icons.h"
#include "misc/lv_color.h"
#include "misc/lv_text.h"
#include "widget.h"
#include "widget_config_list.h"
#include "widget_frame.h"
#include "widgets/chart/lv_chart.h"
#include <stdio.h>
#include <string.h>

/*
 * stock_chart (design SPEC 8.7): the symbol, "1D" and the variation on a header line, the last price in large type with an arrow, and
 * the curve of the last 50 points with a hatching under it and a rule at the bottom. Two layouts chosen from the size of the box
 * (stock_chart_model.h). The widget has two halves that know nothing of each other:
 *   - the DATA: stock_chart_source.h gives a series of numbers or says why it cannot (today AlphaVantage, gold and silver);
 *   - the DRAWING: stock_chart_model.c decides every position, text and arrow, this file applies them.
 * A failed update changes nothing on the screen but the log: the numbers already shown stay, and a widget that never had any
 * says "No data" (symbol and "1D" stay, the price is "––", no curve). The update function still answers ESP_OK (see the end of
 * widget_stock_chart_update_data()).
 */

static const char *TAG = "WIDGET_STOCK_CHART";
static void widget_stock_chart_build(lv_obj_t *screen, widget_t *widget);

#define SEL     (LV_PART_MAIN | LV_STATE_DEFAULT)

esp_err_t widget_stock_chart_draw(lv_obj_t *screen)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_STOCK_CHART, &widget) != ESP_OK)
        return ESP_FAIL;

    widget_stock_chart_build(screen, widget);
    return ESP_OK;
}

esp_err_t widget_stock_chart_erase(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_STOCK_CHART, &widget) != ESP_OK)
        return ESP_FAIL;

    /* The object goes with its children: nothing may keep a pointer to them, or the next data update writes in freed memory. */
    if (widget->lv_obj != NULL)
        lv_obj_delete(widget->lv_obj);
    widget->lv_obj = NULL;
    widget->child = NULL;
    return ESP_OK;
}

/* ─────────────────────────────────────────────────────────────────────────────
 *  The curve: line and hatching
 * ───────────────────────────────────────────────────────────────────────────── */

/* Called for every segment of the line (a draw task of the chart): the black columns of the hatching, one pixel wide every
 * STOCK_CHART_HATCH_STEP pixels, from the line down to the bottom of the chart. They replace the gradient the old widget drew
 * under the line, which a 1-bit panel cannot show. Each column belongs to the one segment that holds its x. */
static void chart_draw_task_cb(lv_event_t *e)
{
    lv_draw_task_t *task = lv_event_get_draw_task(e);
    lv_draw_dsc_base_t *base = task->draw_dsc;

    if (task->type != LV_DRAW_TASK_TYPE_LINE || base->part != LV_PART_ITEMS)
        return;

    lv_obj_t *chart = lv_event_get_target(e);
    const lv_draw_line_dsc_t *line = task->draw_dsc;
    const int x1 = (int)line->p1.x, y1 = (int)line->p1.y;
    const int x2 = (int)line->p2.x, y2 = (int)line->p2.y;

    if (x2 <= x1)
        return;

    lv_draw_rect_dsc_t column;
    lv_draw_rect_dsc_init(&column);
    column.bg_color = lv_color_black();
    column.bg_opa = LV_OPA_COVER;
    column.radius = 0;

    lv_area_t coords;

    lv_obj_get_coords(chart, &coords);
    const int origin = (int)coords.x1;              /* no padding and no border: the content starts at the corner */
    const int bottom = (int)coords.y2 + STOCK_CHART_BASE_H;     /* the columns end on the last row of the rule, which is under the chart object */

    for (int x = stock_chart_hatch_first(x1, x2, origin); x < x2; x += STOCK_CHART_HATCH_STEP)
    {
        const int y = stock_chart_line_y(x, x1, y1, x2, y2);

        if (y > bottom)
            continue;
        const lv_area_t area = { .x1 = x, .y1 = y, .x2 = x, .y2 = bottom };
        lv_draw_rect(base->layer, &column, &area);
    }
}

/* The chart holds the points the model made (0 .. STOCK_CHART_SCALE, the oldest first). Written again only when they changed: the same
 * values would invalidate the chart for nothing, and a refresh of the e-paper is not free. */
static void chart_set_points(stock_chart_t *c, const stock_chart_view_t *v)
{
    if (v->point_count == c->drawn_count && memcmp(v->points, c->drawn, v->point_count * sizeof(v->points[0])) == 0)
        return;

    /* A series shorter than 50 points spreads over the whole width (a point count equal to its length): no empty points. */
    lv_chart_set_point_count(c->chart, v->point_count);
    for (uint32_t i = 0; i < v->point_count; i++)
        lv_chart_set_value_by_id(c->chart, c->series, i, v->points[i]);
    lv_chart_refresh(c->chart);

    memcpy(c->drawn, v->points, v->point_count * sizeof(v->points[0]));
    c->drawn_count = v->point_count;
}

/* ─────────────────────────────────────────────────────────────────────────────
 *  Applying the model to the LVGL objects
 * ───────────────────────────────────────────────────────────────────────────── */

static const lv_font_t *bold_font(int px)
{
    switch (px)
    {
    case 22: return &roboto_bold_22;
    case 28: return &roboto_bold_28;
    case 32: return &roboto_bold_32;
    default: return &roboto_bold_48;
    }
}

static const lv_font_t *reg_font(int px)
{
    return px == 18 ? &roboto_reg_18 : &roboto_reg_16;
}

static const lv_font_t *icon_font(int px)
{
    return px == 32 ? &symbol_nerdfont_32 : &symbol_nerdfont_24;
}

/* A text is written only when it changed: the same text again would invalidate the label for nothing (a flush of the e-paper). */
static void label_set_text(lv_obj_t *label, const char *text)
{
    const char *now = lv_label_get_text(label);

    if (now == NULL || strcmp(now, text) != 0)
        lv_label_set_text(label, text);
}

/* The text before the font: a fresh label says "Text", and "T" is not in the icon font (the fonts of the project are their own
 * fallback: a missing glyph never returns). */
static void label_apply(lv_obj_t *label, const char *text, const lv_font_t *font, int x, int y)
{
    label_set_text(label, text);
    lv_obj_set_style_text_font(label, font, SEL);
    lv_obj_set_style_text_color(label, lv_color_black(), SEL);
    lv_obj_set_pos(label, x, y);
}

static int text_width(const char *text, const lv_font_t *font)
{
    return (int)lv_text_get_width(text, strlen(text), font, 0);
}

/* The space the last glyph of a text leaves to its right: the design anchors the INK of the variation to the margin. */
static int right_bearing(const char *text, const lv_font_t *font)
{
    const size_t n = strlen(text);
    lv_font_glyph_dsc_t g;

    /* Only called with the texts of the model (digits, signs, "No data"): glyphs the fonts have (checked by the host test). */
    if (n == 0 || !lv_font_get_glyph_dsc(font, &g, (uint8_t)text[n - 1], 0))
        return 0;
    const int rb = (int)g.adv_w - ((int)g.ofs_x + (int)g.box_w);

    return rb > 0 ? rb : 0;
}

static void set_hidden(lv_obj_t *obj, bool hidden)
{
    if (hidden)
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

/* Lays the objects out for the size of the box and paints what the series says. Under the LVGL lock. Called by the draw, by the update
 * (the size changed: the class may change) and by the data update (a new series, or none). */
static void stock_chart_apply(widget_t *widget, stock_chart_t *c)
{
    const char *symbol_setting = widget_config_list_get_value(widget->config, "symbol");
    char key[STOCK_CHART_SYMBOL_MAX];
    stock_chart_layout_t l;
    stock_chart_view_t v;

    /* The numbers of another symbol are not the numbers of this one: a symbol that was changed shows no data until its own arrive. */
    stock_chart_clean_symbol(symbol_setting, key, sizeof(key));
    if (c->has_data && strcmp(key, c->data_symbol) != 0)
        c->has_data = false;

    stock_chart_layout(widget->width, widget->height, &l);
    stock_chart_view(symbol_setting, c->has_data, c->data.points, c->data.count, &v);

    const lv_font_t *sym_font = bold_font(l.symbol_px);
    const lv_font_t *small_font = reg_font(l.timeframe_px);
    const lv_font_t *price_font = bold_font(l.price_px);

    /* header: symbol, "1D", variation (right) */
    const int tf_w = text_width(STOCK_CHART_TIMEFRAME, small_font);
    const int diff_w = text_width(v.diff, small_font);
    const int diff_x = stock_chart_diff_x(&l, widget->width, diff_w - right_bearing(v.diff, small_font));
    int sym_w = text_width(v.symbol, sym_font);
    const int sym_max = stock_chart_symbol_max_w(&l, tf_w, diff_x);

    if (sym_w > sym_max)
        sym_w = sym_max;                /* cut with "..." by the label */
    if (sym_w < 1)
        sym_w = 1;

    label_apply(c->symbol_label, v.symbol, sym_font, l.symbol_x, l.symbol_y);
    lv_obj_set_size(c->symbol_label, sym_w, lv_font_get_line_height(sym_font));     /* a fixed height: the dots need one line */
    label_apply(c->timeframe_label, STOCK_CHART_TIMEFRAME, small_font, stock_chart_timeframe_x(&l, sym_w), l.timeframe_y);
    label_apply(c->diff_label, v.diff, small_font, diff_x, l.diff_y);

    /* price and arrow */
    label_apply(c->price_label, v.price, price_font, l.price_x, l.price_y);
    set_hidden(c->arrow_label, v.arrow == STOCK_ARROW_NONE);
    label_apply(c->arrow_label, v.arrow == STOCK_ARROW_DOWN ? ICON_SYSTEM_TRIANGLE_DOWN : (v.arrow == STOCK_ARROW_UP ? ICON_SYSTEM_TRIANGLE_UP : ""),
            icon_font(l.arrow_px), stock_chart_arrow_x(&l, text_width(v.price, price_font)), l.arrow_y);

    /* curve and rule */
    lv_obj_set_pos(c->chart, l.chart_x, l.chart_y);
    lv_obj_set_size(c->chart, l.chart_w, l.curve_h);
    set_hidden(c->chart, !v.has_data);
    if (v.has_data)
        chart_set_points(c, &v);
    lv_obj_set_pos(c->base, l.base_x, l.base_y);
    lv_obj_set_size(c->base, l.base_w, l.base_h);
}

esp_err_t widget_stock_chart_update(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_STOCK_CHART, &widget) != ESP_OK)
        return ESP_FAIL;

    stock_chart_t *c = (stock_chart_t *)widget->child;
    if (widget->lv_obj == NULL || c == NULL)
        return ESP_FAIL;

    lv_obj_set_size(widget->lv_obj, widget->width, widget->height);
    lv_obj_set_pos(widget->lv_obj, widget->pos_x, widget->pos_y);
    widget_frame_apply(widget->lv_obj, widget->width, widget->height);   /* the size may have crossed the limit */
    stock_chart_apply(widget, c);                                        /* and the class of layout with it */
    return ESP_OK;
}

esp_err_t widget_stock_chart_update_data(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_STOCK_CHART, &widget) != ESP_OK)
        return ESP_FAIL;

    stock_chart_t *c = (stock_chart_t *)widget->child;
    const char *symbol = widget_config_list_get_value(widget->config, "symbol");
    if (c == NULL || widget->lv_obj == NULL || symbol == NULL)
        return ESP_FAIL;

    const stock_source_request_t req = {
        .symbol = symbol,
        .interval = widget_config_list_get_value(widget->config, "interval"),
        .apikey = widget_config_list_get_value(widget->config, "apikey"),
        .function = widget_config_list_get_value(widget->config, "function"),
    };

    /* The source writes its series only when it succeeds, whole: `c->data` is either the old one or the new one, never a mix. */
    const stock_src_status_t status = stock_source_fetch(&req, &c->data);

    if (status == STOCK_SRC_OK)
    {
        c->has_data = true;
        stock_chart_clean_symbol(symbol, c->data_symbol, sizeof(c->data_symbol));
    }
    else
    {
        ESP_LOGW(TAG, "update failed (%s): %s", stock_source_status_name(status),
                c->has_data ? "the numbers already shown stay" : "no data to show");
    }
    stock_chart_apply(widget, c);

    /* Always ESP_OK once the widget is drawn, like the old widget: the update manager reads ESP_FAIL as "this widget has no data" and may
     * replace the screen with its system "No data" screen, which would hide the numbers kept on purpose. The failure is in the log and
     * on the box itself ("No data" when there never was any). */
    return ESP_OK;
}

/* ─────────────────────────────────────────────────────────────────────────────
 *  Construction LVGL
 * ───────────────────────────────────────────────────────────────────────────── */

static lv_obj_t *label_create(lv_obj_t *parent)
{
    lv_obj_t *label = lv_label_create(parent);

    lv_label_set_text(label, "");           /* before any font: see label_apply() */
    lv_obj_set_style_pad_all(label, 0, SEL);
    lv_obj_set_style_bg_opa(label, LV_OPA_TRANSP, SEL);
    lv_obj_set_style_border_width(label, 0, SEL);
    return label;
}

static lv_obj_t *plain_object(lv_obj_t *parent)
{
    lv_obj_t *obj = lv_obj_create(parent);

    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(obj, 0, SEL);
    lv_obj_set_style_border_width(obj, 0, SEL);
    lv_obj_set_style_pad_all(obj, 0, SEL);
    return obj;
}

static void widget_stock_chart_build(lv_obj_t *screen, widget_t *widget)
{
    static stock_chart_t s_child;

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

    s_child.symbol_label    = label_create(widget->lv_obj);
    s_child.timeframe_label = label_create(widget->lv_obj);
    s_child.diff_label      = label_create(widget->lv_obj);
    s_child.price_label     = label_create(widget->lv_obj);
    s_child.arrow_label     = label_create(widget->lv_obj);
    lv_label_set_long_mode(s_child.symbol_label, LV_LABEL_LONG_DOT);    /* "BTCUSDT..." when the symbol does not fit the header */

    /* The curve: a LINE chart of 50 points, a line of STOCK_CHART_LINE_WIDTH px, no point, no grid, no border. Its Y axis is fixed
     * (0 .. STOCK_CHART_SCALE): the model scales the prices into it. The hatching is drawn by chart_draw_task_cb. */
    s_child.chart = lv_chart_create(widget->lv_obj);
    lv_obj_remove_flag(s_child.chart, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(s_child.chart, LV_OPA_TRANSP, SEL);
    lv_obj_set_style_radius(s_child.chart, 0, SEL);
    lv_obj_set_style_border_width(s_child.chart, 0, SEL);
    lv_obj_set_style_pad_all(s_child.chart, 0, SEL);
    lv_chart_set_type(s_child.chart, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(s_child.chart, STOCK_CHART_POINTS_MAX);
    lv_chart_set_div_line_count(s_child.chart, 0, 0);
    lv_chart_set_range(s_child.chart, LV_CHART_AXIS_PRIMARY_Y, 0, STOCK_CHART_SCALE);
    lv_obj_set_style_size(s_child.chart, 0, 0, LV_PART_INDICATOR);      /* no dot on the line */
    lv_obj_set_style_line_width(s_child.chart, STOCK_CHART_LINE_WIDTH, LV_PART_ITEMS);
    s_child.series = lv_chart_add_series(s_child.chart, lv_color_black(), LV_CHART_AXIS_PRIMARY_Y);
    lv_obj_add_flag(s_child.chart, LV_OBJ_FLAG_SEND_DRAW_TASK_EVENTS);
    lv_obj_add_event_cb(s_child.chart, chart_draw_task_cb, LV_EVENT_DRAW_TASK_ADDED, NULL);

    s_child.base = plain_object(widget->lv_obj);
    lv_obj_set_style_bg_color(s_child.base, lv_color_black(), SEL);
    lv_obj_set_style_bg_opa(s_child.base, LV_OPA_COVER, SEL);

    /* Nothing is known yet: "No data" until the first update brings a series. */
    stock_chart_apply(widget, &s_child);
}
