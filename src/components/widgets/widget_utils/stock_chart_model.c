#include "stock_chart_model.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* See stock_chart_model.h. Numbers of the layouts: design SPEC 8.7, tables "stock_chart S / M : éléments". */

stock_chart_class_t stock_chart_class(int w, int h)
{
    return (w >= STOCK_CHART_M_W && h >= STOCK_CHART_M_H) ? STOCK_CHART_M : STOCK_CHART_S;
}

void stock_chart_layout(int w, int h, stock_chart_layout_t *out)
{
    *out = (stock_chart_layout_t){ 0 };
    out->cls = stock_chart_class(w, h);
    out->header_gap = 12;
    out->diff_right = STOCK_CHART_MARGIN;
    out->symbol_x = STOCK_CHART_MARGIN;
    out->chart_x = STOCK_CHART_MARGIN;
    out->base_h = STOCK_CHART_BASE_H;

    int chart_top_gap;      /* what sits above the chart and under it (the box minus these is the height of the chart) */

    if (out->cls == STOCK_CHART_M)
    {
        out->symbol_px = 28;
        out->timeframe_px = 18;
        out->price_px = 48;
        out->arrow_px = 32;
        out->symbol_y = 12;
        out->timeframe_y = 20;
        out->timeframe_gap = 8;     /* 10 px between the ink of the symbol and the ink of "1D" in the design: 8 between the label boxes */
        out->diff_y = 20;
        out->price_x = 14;
        out->price_y = 44;
        out->arrow_y = 57;
        out->arrow_gap = 9;         /* 12 px between the inks */
        out->chart_y = 104;
        chart_top_gap = 120;
    }
    else
    {
        out->symbol_px = 22;
        out->timeframe_px = 16;
        out->price_px = 32;
        out->arrow_px = 24;
        out->symbol_y = 11;
        out->timeframe_y = 16;
        out->timeframe_gap = 5;     /* 8 px between the inks: 5 between the label boxes */
        out->diff_y = 16;
        out->price_x = 15;
        out->price_y = 35;
        out->arrow_y = 42;
        out->arrow_gap = 11;        /* 12 px between the inks */
        out->chart_y = 80;
        chart_top_gap = 96;
    }

    out->chart_w = w - 2 * STOCK_CHART_MARGIN;
    out->chart_h = h - chart_top_gap;
    if (out->chart_w < 8)           /* a box under size.min: never a negative size */
        out->chart_w = 8;
    if (out->chart_h < 8)
        out->chart_h = 8;

    out->curve_h = out->chart_h - out->base_h;

    out->base_x = out->chart_x;
    out->base_w = out->chart_w;
    out->base_y = out->chart_y + out->chart_h - out->base_h;
}

int stock_chart_timeframe_x(const stock_chart_layout_t *l, int symbol_w)
{
    return l->symbol_x + symbol_w + l->timeframe_gap;
}

int stock_chart_diff_x(const stock_chart_layout_t *l, int box_w, int ink_w)
{
    int x = box_w - l->diff_right - ink_w;

    return x < l->chart_x ? l->chart_x : x;
}

int stock_chart_symbol_max_w(const stock_chart_layout_t *l, int timeframe_w, int diff_x)
{
    int w = diff_x - l->header_gap - timeframe_w - l->timeframe_gap - l->symbol_x;

    return w < 0 ? 0 : w;
}

int stock_chart_arrow_x(const stock_chart_layout_t *l, int price_w)
{
    return l->price_x + price_w + l->arrow_gap;
}

/* ───────────────────────── what a series looks like ───────────────────────── */

void stock_chart_clean_symbol(const char *in, char *out, size_t size)
{
    size_t used = 0;

    if (out == NULL || size == 0)
        return;
    out[0] = '\0';
    if (in == NULL)
        return;

    const unsigned char *p = (const unsigned char *)in;
    while (*p == ' ')
        p++;
    for (; *p != '\0' && used + 1 < size; p++)
    {
        if (*p >= 0x20 && *p <= 0x7E)
            out[used++] = (char)*p;
        else if ((*p & 0xC0) != 0x80)       /* a lead byte or a control character: one '?'; the continuation bytes follow it */
            out[used++] = '?';
    }
    while (used > 0 && out[used - 1] == ' ')
        used--;
    out[used] = '\0';
}

bool stock_chart_normalize(const double *prices, uint32_t count, int32_t *out)
{
    if (prices == NULL || out == NULL || count < 2)
        return false;

    double min = prices[0], max = prices[0];
    for (uint32_t i = 0; i < count; i++)
    {
        if (!isfinite(prices[i]))
            return false;
        if (prices[i] < min)
            min = prices[i];
        if (prices[i] > max)
            max = prices[i];
    }

    /* The axis of the old widget: [min - pad, max + pad], pad = max(range / 8, max / 100). The margin of a percent of the price keeps a
     * flat series from filling the box with noise, the eighth of the range keeps a lively one off the edges. */
    const double range = max - min;
    double pad = fmax(range / 8.0, max / 100.0);

    if (!(pad > 0.0))
        pad = 1.0;              /* a flat series at 0 or below: any margin will do */
    const double lo = min - pad;
    const double span = (max + pad) - lo;

    for (uint32_t i = 0; i < count; i++)
    {
        double v = floor((prices[i] - lo) / span * STOCK_CHART_SCALE + 0.5);

        if (v < 0.0)
            v = 0.0;
        if (v > STOCK_CHART_SCALE)
            v = STOCK_CHART_SCALE;
        out[i] = (int32_t)v;
    }
    return true;
}

/* "+0.00" and "-0.00" both read as zero; the sign of a zero is always '+'. */
static bool signed_text_is_zero(char *text)
{
    if (strcmp(text + 1, "0.00") != 0)
        return false;
    text[0] = '+';
    return true;
}

static void view_no_data(const char *symbol_setting, stock_chart_view_t *out)
{
    *out = (stock_chart_view_t){ 0 };
    stock_chart_clean_symbol(symbol_setting, out->symbol, sizeof(out->symbol));
    snprintf(out->price, sizeof(out->price), "%s", STOCK_CHART_NODATA_PRICE);
    snprintf(out->diff, sizeof(out->diff), "%s", STOCK_CHART_NODATA_DIFF);
}

void stock_chart_view(const char *symbol_setting, bool has_data, const double *prices, uint32_t count, stock_chart_view_t *out)
{
    if (!has_data || prices == NULL || count < 2)
    {
        view_no_data(symbol_setting, out);
        return;
    }

    const uint32_t n = count > STOCK_CHART_POINTS_MAX ? STOCK_CHART_POINTS_MAX : count;
    const double *p = prices + (count - n);
    int32_t points[STOCK_CHART_POINTS_MAX];

    if (!stock_chart_normalize(p, n, points))      /* also refuses a price that is not finite */
    {
        view_no_data(symbol_setting, out);
        return;
    }

    *out = (stock_chart_view_t){ 0 };
    out->has_data = true;
    stock_chart_clean_symbol(symbol_setting, out->symbol, sizeof(out->symbol));
    out->point_count = n;
    memcpy(out->points, points, n * sizeof(points[0]));

    const double last = p[n - 1];
    const double prev = p[n - 2];
    const double diff = last - prev;
    const double percent = (prev != 0.0) ? (diff / prev) * 100.0 : 0.0;
    char dtxt[24], ptxt[24];     /* what an absurd percentage would not fit is cut: the sign and the first digits stay */

    snprintf(out->price, sizeof(out->price), "%.2f", last);
    if (strcmp(out->price, "-0.00") == 0)
        snprintf(out->price, sizeof(out->price), "0.00");

    snprintf(dtxt, sizeof(dtxt), "%+.2f", diff);
    snprintf(ptxt, sizeof(ptxt), "%+.2f", percent);
    const bool diff_zero = signed_text_is_zero(dtxt);
    const bool pct_zero = signed_text_is_zero(ptxt);
    snprintf(out->diff, sizeof(out->diff), "%s  (%s%%)", dtxt, ptxt);

    if (!diff_zero)
        out->arrow = dtxt[0] == '+' ? STOCK_ARROW_UP : STOCK_ARROW_DOWN;
    else if (!pct_zero)
        out->arrow = ptxt[0] == '+' ? STOCK_ARROW_UP : STOCK_ARROW_DOWN;
    else
        out->arrow = STOCK_ARROW_NONE;
}

/* ───────────────────────── under the line ───────────────────────── */

int stock_chart_hatch_first(int x_from, int x_to, int origin)
{
    int d = (x_from - origin) % STOCK_CHART_HATCH_STEP;

    if (d < 0)
        d += STOCK_CHART_HATCH_STEP;
    const int x = d == 0 ? x_from : x_from + (STOCK_CHART_HATCH_STEP - d);

    return x < x_to ? x : x_to;
}

int stock_chart_line_y(int x, int x1, int y1, int x2, int y2)
{
    if (x2 == x1)
        return y1;
    return y1 + (int)floor((double)(y2 - y1) * (double)(x - x1) / (double)(x2 - x1) + 0.5);
}
