#ifndef STOCK_CHART_H
#define STOCK_CHART_H

#include "esp_err.h"
#include "misc/lv_types.h"
#include "stock_chart_model.h"
#include "stock_chart_source.h"

#define STOCK_CHART_FILE_PATH "stock_chart.json"
#define STOCK_HISTORY_MAX_POINTS STOCK_CHART_POINTS_MAX

/* The objects of a drawn widget and what they show (design SPEC 8.7). The widget keeps the last series that came (`data`), so that
 * the layout can be redone alone (a PUT that resizes the box redraws what the widget holds without asking the source) and so that
 * an update that fails leaves the numbers on the screen. */
typedef struct stock_chart_s {
    lv_obj_t            *symbol_label;
    lv_obj_t            *timeframe_label;
    lv_obj_t            *diff_label;
    lv_obj_t            *price_label;
    lv_obj_t            *arrow_label;       /* hidden when the variation is nil and without data */
    lv_obj_t            *chart;             /* hidden without data */
    lv_obj_t            *base;              /* the 2 px rule under the curve, always there (a plain object, not part of the chart) */
    lv_chart_series_t   *series;

    stock_series_t      data;               /* the last good series: only a successful update writes here (stock_source_fetch's contract) */
    bool                has_data;
    char                data_symbol[STOCK_CHART_SYMBOL_MAX];    /* the symbol setting `data` was fetched for: another symbol shows no data */

    int32_t             drawn[STOCK_CHART_POINTS_MAX];          /* what the chart holds, to write it again only when it changed */
    uint32_t            drawn_count;
} stock_chart_t;

#ifdef __cplusplus
extern "C" {
#endif

    esp_err_t   widget_stock_chart_draw(lv_obj_t *screen);
    esp_err_t   widget_stock_chart_erase(void);
    esp_err_t   widget_stock_chart_update(void);
    esp_err_t   widget_stock_chart_update_data(void);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif
