#ifndef STOCK_CHART_MODEL_H
#define STOCK_CHART_MODEL_H

/*
 * Pure logic of the stock_chart widget (design SPEC 8.7, rework of 2026-12-20): which of the two layouts a box gets, where
 * each element goes, what a series of prices looks like (texts, arrow, the points handed to the chart) and what is drawn
 * under the line. No ESP-IDF call and no LVGL: gcc on the host tests it (components/widgets/tests/host/run-stock-chart.sh).
 * The drawing is widget/stock_chart.c, which only applies what this file decides. The data come from stock_chart_source.h:
 * this file never sees where a series was fetched.
 *
 * Every coordinate is relative to the top-left corner of the box. The 4 px frame of the box (widget_frame.h) takes nothing
 * from the content area, so the positions are the ones of the design.
 *
 * Numbers of a series are `double`. A price is read from text ("4235.60") and shown with two decimals, so the arithmetic is
 * done in double: the difference of two prices is then the difference of the decimals the user reads, not of two rounded
 * floats. 50 of them are 400 bytes.
 *
 * The chart: the Y axis of the LVGL chart is FIXED, 0 .. STOCK_CHART_SCALE, whatever the prices are. The model scales the
 * series into it (stock_chart_normalize): the old code gave the chart `(int32_t)price`, which makes a curve of a price of
 * 1.08 or 0.12 a flat line or a staircase. A price of 0.00001 or of 100000 is drawn like any other.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    STOCK_CHART_S = 0,      /* 300 x 140 (size.min): header Bold 22 / Regular 16, price Bold 32, chart 268 x 44 */
    STOCK_CHART_M           /* 400 x 200 (the default): header Bold 28 / Regular 18, price Bold 48, chart 368 x 80 */
} stock_chart_class_t;

/* M from 400 x 200, S below (integer comparisons, both directions). */
#define STOCK_CHART_M_W     400
#define STOCK_CHART_M_H     200

stock_chart_class_t stock_chart_class(int w, int h);

/* ───────────────────────── layout ───────────────────────── */

#define STOCK_CHART_MARGIN          16      /* left of the symbol and of the chart, and the right end of the chart and of the variation (ink) */
#define STOCK_CHART_POINTS_MAX      50      /* the chart shows the last 50 points of a series */
#define STOCK_CHART_SYMBOL_MAX      24      /* bytes of a symbol kept for the display, NUL included */
#define STOCK_CHART_SCALE           10000   /* the fixed Y range of the chart: 0 .. STOCK_CHART_SCALE */
#define STOCK_CHART_HATCH_STEP      4       /* a black column of 1 px every 4 px under the line */
#define STOCK_CHART_LINE_WIDTH      2       /* px, the line of the curve */
#define STOCK_CHART_BASE_H          2       /* px, the rule under the curve: the last two rows of the box of the chart */

typedef struct {
    stock_chart_class_t cls;
    int     symbol_px;              /* roboto_bold_<symbol_px>: 22 (S) or 28 (M) */
    int     timeframe_px;           /* roboto_reg_<px> of "1D" and of the variation: 16 (S) or 18 (M) */
    int     price_px;               /* roboto_bold_<price_px>: 32 (S) or 48 (M) */
    int     arrow_px;               /* symbol_nerdfont_<arrow_px>: 24 (S) or 32 (M) */
    int     symbol_x, symbol_y;     /* the box of the symbol label */
    int     timeframe_y, timeframe_gap;   /* "1D" follows the symbol: x = symbol_x + symbol width + timeframe_gap */
    int     diff_y;                 /* the variation ends diff_right (ink) from the right edge of the box */
    int     diff_right;
    int     header_gap;             /* free space kept between "1D" and the variation: 12 */
    int     price_x, price_y;
    int     arrow_y, arrow_gap;     /* the arrow follows the price: x = price_x + price width + arrow_gap */
    int     chart_x, chart_y, chart_w, chart_h;  /* the box of the chart: the curve, the hatching and the rule */
    int     curve_h;                /* the height of the LVGL chart object: chart_h - base_h. The curve is scaled into it, so that its margins
                                       above and below are equal (as in the design) and it never reaches the rule */
    int     base_x, base_y, base_w, base_h;     /* the 2 px rule: the last two rows of the box of the chart */
} stock_chart_layout_t;

/* Where everything goes in a box of w x h. Everything is anchored to the top-left corner; the chart and its base stretch to 16 px from
 * the right edge, and the chart also grows with the height (h - 96 in S, h - 120 in M: the only element that stretches). */
void stock_chart_layout(int w, int h, stock_chart_layout_t *out);

/* The positions that depend on the width of a text, measured by the caller with the real font (this file does not know the fonts).
 *   timeframe_x:   after the symbol label of `symbol_w` px.
 *   diff_x:        the variation is anchored by its INK, 16 px from the right edge of the box: `ink_w` is the width of the text minus
 *                  the right side bearing of its last glyph (the design measures the ink, so "+12.40  (+0.29%)" and "No data" end at the
 *                  same column). Never left of the chart.
 *   symbol_max_w:  the width the symbol may take so that "1D" still ends `header_gap` px before the variation (a symbol of six
 *                  letters such as BTCUSD always fits): longer symbols are cut with "..." by the label. At least 0.
 *   arrow_x:       after the price label of `price_w` px. */
int stock_chart_timeframe_x(const stock_chart_layout_t *l, int symbol_w);
int stock_chart_diff_x(const stock_chart_layout_t *l, int box_w, int ink_w);
int stock_chart_symbol_max_w(const stock_chart_layout_t *l, int timeframe_w, int diff_x);
int stock_chart_arrow_x(const stock_chart_layout_t *l, int price_w);

/* ───────────────────────── what a series looks like ───────────────────────── */

typedef enum {
    STOCK_ARROW_NONE = 0,       /* no variation, or no data */
    STOCK_ARROW_UP,             /* ICON_SYSTEM_TRIANGLE_UP (U+F1A0A) */
    STOCK_ARROW_DOWN            /* ICON_SYSTEM_TRIANGLE_DOWN (U+F1A09) */
} stock_arrow_t;

typedef struct {
    bool            has_data;
    char            symbol[STOCK_CHART_SYMBOL_MAX];     /* what the label shows: printable ASCII only (see stock_chart_clean_symbol) */
    char            price[24];                          /* "4235.60", "––" without data */
    char            diff[56];                           /* "+12.40  (+0.29%)", "No data" without data */
    stock_arrow_t   arrow;
    uint32_t        point_count;                        /* 0 without data, else 2 .. STOCK_CHART_POINTS_MAX */
    int32_t         points[STOCK_CHART_POINTS_MAX];     /* 0 .. STOCK_CHART_SCALE, the oldest first: what the chart is given */
} stock_chart_view_t;

#define STOCK_CHART_NODATA_PRICE    "\xE2\x80\x93\xE2\x80\x93"      /* two U+2013, in the Bold fonts of the layouts */
#define STOCK_CHART_NODATA_DIFF     "No data"
#define STOCK_CHART_TIMEFRAME       "1D"        /* fixed text: the setting `interval` does not change it */

/* The symbol of the setting, made safe for the label: the project's fonts are their own fallback, so a code point they lack hangs the
 * LVGL task for ever. Only printable ASCII (U+0020 .. U+007E) is kept, every other byte becomes '?', and the text is cut to `size` - 1
 * bytes (STOCK_CHART_SYMBOL_MAX). NULL gives "". Leading and trailing spaces are dropped. */
void stock_chart_clean_symbol(const char *in, char *out, size_t size);

/* Scales `count` prices (>= 2, all finite) into the fixed range of the chart: out[i] in 0 .. STOCK_CHART_SCALE. The axis is
 * [min - pad, max + pad] with pad = max(range / 8, max / 100), as before; a flat series sits in the middle band. Returns false (and
 * writes nothing) for fewer than 2 points or a value that is not finite. */
bool stock_chart_normalize(const double *prices, uint32_t count, int32_t *out);

/* What the box shows. `has_data` false, or fewer than 2 prices, or a price that is not finite: the "no data" state (symbol and "1D"
 * stay, the variation is "No data", the price "––", no arrow, no curve). Otherwise only the last STOCK_CHART_POINTS_MAX prices count.
 * The price is the last one, the variation the last minus the one before and its percentage of that one (0 when it is 0), both with two
 * decimals. The arrow follows the sign of what is WRITTEN: up when the variation reads positive, down when it reads negative, none when
 * it reads +0.00 (+0.00%) (a variation of 0.004 is not an arrow, and "-0.00" is never printed). */
void stock_chart_view(const char *symbol_setting, bool has_data, const double *prices, uint32_t count, stock_chart_view_t *out);

/* ───────────────────────── under the line ───────────────────────── */

/* The columns under a segment of the line (callback of the chart): the first x of [x_from, x_to) that is a column, columns being the x
 * with (x - origin) % STOCK_CHART_HATCH_STEP == 0, or x_to when there is none. */
int stock_chart_hatch_first(int x_from, int x_to, int origin);

/* The y of the line at column x on the segment (x1, y1) - (x2, y2): linear interpolation, rounded to the nearest pixel (the segment of a
 * single column x1 == x2 gives y1). */
int stock_chart_line_y(int x, int x1, int y1, int x2, int y2);

#ifdef __cplusplus
}
#endif

#endif /* STOCK_CHART_MODEL_H */
