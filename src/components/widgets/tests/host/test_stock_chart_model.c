/* Host test of stock_chart_model.c: the class of a box, the layout tables of the design (SPEC 8.7), the anchors that depend on the width of
 * a text, the symbol cleaning, the scaling of a series into the fixed range of the chart (the prices with decimals: defect 2), what the
 * box shows (texts, arrow, "No data": defect 3), and the columns under the line. Pure C: gcc, ASan and UBSan.
 * Exit status 0 = every check passed. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "stock_chart_model.h"

static int g_checks, g_failed;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_STR(a, b) do { const char *x_ = (a), *y_ = (b); g_checks++; if (strcmp(x_, y_) != 0) { g_failed++; \
    printf("FAIL %s:%d: %s is \"%s\", wanted \"%s\"\n", __FILE__, __LINE__, #a, x_, y_); } } while (0)
#define CHECK_INT(a, b) do { long x_ = (long)(a), y_ = (long)(b); g_checks++; if (x_ != y_) { g_failed++; \
    printf("FAIL %s:%d: %s is %ld, wanted %ld\n", __FILE__, __LINE__, #a, x_, y_); } } while (0)

/* ------------------------------------------------------------------ the class of a box */

static void test_class(void)
{
    CHECK(stock_chart_class(300, 140) == STOCK_CHART_S);        /* size.min */
    CHECK(stock_chart_class(400, 200) == STOCK_CHART_M);        /* the default size */
    CHECK(stock_chart_class(399, 200) == STOCK_CHART_S);        /* both directions count */
    CHECK(stock_chart_class(400, 199) == STOCK_CHART_S);
    CHECK(stock_chart_class(800, 199) == STOCK_CHART_S);        /* wide and flat */
    CHECK(stock_chart_class(399, 480) == STOCK_CHART_S);        /* tall and narrow */
    CHECK(stock_chart_class(800, 480) == STOCK_CHART_M);
    CHECK(stock_chart_class(1, 1) == STOCK_CHART_S);
    CHECK(stock_chart_class(0, 0) == STOCK_CHART_S);
}

/* ------------------------------------------------------------------ the layout tables of the design */

static void test_layout(void)
{
    stock_chart_layout_t l;

    /* S 300 x 140 (SPEC 8.7, "stock_chart S : éléments") */
    stock_chart_layout(300, 140, &l);
    CHECK(l.cls == STOCK_CHART_S);
    CHECK_INT(l.symbol_px, 22);
    CHECK_INT(l.timeframe_px, 16);
    CHECK_INT(l.price_px, 32);
    CHECK_INT(l.arrow_px, 24);
    CHECK_INT(l.symbol_x, 16);
    CHECK_INT(l.symbol_y, 11);
    CHECK_INT(l.timeframe_y, 16);
    CHECK_INT(l.diff_y, 16);
    CHECK_INT(l.price_x, 15);
    CHECK_INT(l.price_y, 35);
    CHECK_INT(l.arrow_y, 42);
    CHECK_INT(l.chart_x, 16);
    CHECK_INT(l.chart_y, 80);
    CHECK_INT(l.chart_w, 268);
    CHECK_INT(l.chart_h, 44);
    CHECK_INT(l.curve_h, 42);                   /* the chart object stops above the rule: the margins of the design are equal */
    CHECK_INT(l.base_x, 16);
    CHECK_INT(l.base_y, 122);
    CHECK_INT(l.base_w, 268);
    CHECK_INT(l.base_h, 2);
    CHECK_INT(l.header_gap, 12);

    /* M 400 x 200 */
    stock_chart_layout(400, 200, &l);
    CHECK(l.cls == STOCK_CHART_M);
    CHECK_INT(l.symbol_px, 28);
    CHECK_INT(l.timeframe_px, 18);
    CHECK_INT(l.price_px, 48);
    CHECK_INT(l.arrow_px, 32);
    CHECK_INT(l.symbol_x, 16);
    CHECK_INT(l.symbol_y, 12);
    CHECK_INT(l.timeframe_y, 20);
    CHECK_INT(l.diff_y, 20);
    CHECK_INT(l.price_x, 14);
    CHECK_INT(l.price_y, 44);
    CHECK_INT(l.arrow_y, 57);
    CHECK_INT(l.chart_x, 16);
    CHECK_INT(l.chart_y, 104);
    CHECK_INT(l.chart_w, 368);
    CHECK_INT(l.chart_h, 80);
    CHECK_INT(l.curve_h, 78);
    CHECK_INT(l.base_x, 16);
    CHECK_INT(l.base_y, 182);
    CHECK_INT(l.base_w, 368);
    CHECK_INT(l.base_h, 2);

    /* the chart is the only element that stretches: h - 96 in S, h - 120 in M, w - 32 in both; the base follows its bottom */
    stock_chart_layout(340, 180, &l);
    CHECK(l.cls == STOCK_CHART_S);
    CHECK_INT(l.chart_w, 308);
    CHECK_INT(l.chart_h, 84);
    CHECK_INT(l.base_y, 80 + 84 - 2);
    CHECK_INT(l.price_y, 35);                   /* nothing else moved */
    stock_chart_layout(780, 464, &l);
    CHECK(l.cls == STOCK_CHART_M);
    CHECK_INT(l.chart_w, 748);
    CHECK_INT(l.chart_h, 344);
    CHECK_INT(l.base_y, 104 + 344 - 2);
    CHECK_INT(l.symbol_y, 12);
    CHECK_INT(l.arrow_y, 57);

    /* a box under size.min never gives a chart a negative size */
    stock_chart_layout(10, 10, &l);
    CHECK(l.chart_w >= 8 && l.chart_h >= 8 && l.curve_h >= 6);
    stock_chart_layout(0, 0, &l);
    CHECK(l.chart_w >= 8 && l.chart_h >= 8 && l.curve_h >= 6);
}

/* ------------------------------------------------------------------ anchors: the widths are the ones of the real fonts (measured by the bench) */

static void test_anchors(void)
{
    stock_chart_layout_t s, m;

    stock_chart_layout(300, 140, &s);
    stock_chart_layout(400, 200, &m);

    /* "1D" after the symbol: XAU is 44 px in Bold 22 and 55 in Bold 28 (the boxes of the design: 65 and 79) */
    CHECK_INT(stock_chart_timeframe_x(&s, 44), 65);
    CHECK_INT(stock_chart_timeframe_x(&m, 55), 79);

    /* the variation, anchored by its ink 16 px from the right edge: ink = width of the text minus the side bearing of its last glyph.
     * S: "+12.40  (+0.29%)" 121 px, ")" leaves 2; "No data" 56 px, "a" leaves 2. M: 133 px, ")" leaves 1; "No data" 63, "a" leaves 2 */
    CHECK_INT(stock_chart_diff_x(&s, 300, 121 - 2), 165);
    CHECK_INT(stock_chart_diff_x(&s, 300, 111 - 2), 175);
    CHECK_INT(stock_chart_diff_x(&s, 300, 112 - 2), 174);
    CHECK_INT(stock_chart_diff_x(&s, 300, 56 - 2), 230);
    CHECK_INT(stock_chart_diff_x(&m, 400, 133 - 1), 252);
    CHECK_INT(stock_chart_diff_x(&m, 400, 123 - 1), 262);
    CHECK_INT(stock_chart_diff_x(&m, 400, 63 - 2), 323);
    /* a box that grows moves the variation with its right edge */
    CHECK_INT(stock_chart_diff_x(&s, 340, 121 - 2), 205);
    /* never left of the chart, whatever the text */
    CHECK_INT(stock_chart_diff_x(&s, 300, 1000), 16);

    /* the arrow after the price: "4235.60" is 117 px in Bold 32 and 182 in Bold 48 (143 and 205 in the design) */
    CHECK_INT(stock_chart_arrow_x(&s, 117), 143);
    CHECK_INT(stock_chart_arrow_x(&m, 182), 205);

    /* the room of the symbol: "1D" ends 12 px before the variation. S with the widest variation of the design (ink 146) keeps room for BTCUSD (85 px) */
    const int diff_x_worst_s = stock_chart_diff_x(&s, 300, 148 - 2);
    CHECK(stock_chart_symbol_max_w(&s, 20, diff_x_worst_s) >= 85);
    const int diff_x_worst_m = stock_chart_diff_x(&m, 400, 163 - 1);
    CHECK(stock_chart_symbol_max_w(&m, 22, diff_x_worst_m) >= 106);       /* BTCUSD in Bold 28 */
    /* with the usual variation there is much more room, with a very long one none: never negative */
    CHECK(stock_chart_symbol_max_w(&s, 20, 165) > 100);
    CHECK_INT(stock_chart_symbol_max_w(&s, 20, 20), 0);
    CHECK(stock_chart_symbol_max_w(&s, 20, 0) == 0);
    /* and "1D" really ends header_gap before the variation when the symbol takes all the room */
    {
        const int max_w = stock_chart_symbol_max_w(&s, 20, 165);
        CHECK_INT(stock_chart_timeframe_x(&s, max_w) + 20 + s.header_gap, 165);
    }
}

/* ------------------------------------------------------------------ the symbol of the setting */

static void test_clean_symbol(void)
{
    char out[STOCK_CHART_SYMBOL_MAX];

    stock_chart_clean_symbol("XAU", out, sizeof(out));
    CHECK_STR(out, "XAU");
    stock_chart_clean_symbol("BTC-USD", out, sizeof(out));
    CHECK_STR(out, "BTC-USD");
    stock_chart_clean_symbol("  XAU  ", out, sizeof(out));
    CHECK_STR(out, "XAU");
    stock_chart_clean_symbol("^GSPC", out, sizeof(out));
    CHECK_STR(out, "^GSPC");
    stock_chart_clean_symbol(NULL, out, sizeof(out));
    CHECK_STR(out, "");
    stock_chart_clean_symbol("", out, sizeof(out));
    CHECK_STR(out, "");
    stock_chart_clean_symbol("    ", out, sizeof(out));
    CHECK_STR(out, "");

    /* a code point the fonts lack hangs the LVGL task: only printable ASCII gets through, one '?' per UTF-8 character */
    stock_chart_clean_symbol("EUR\xE2\x82\xAC", out, sizeof(out));      /* the euro sign (3 bytes) */
    CHECK_STR(out, "EUR?");
    stock_chart_clean_symbol("\xCE\xB1\xCE\xB2", out, sizeof(out));     /* two Greek letters (2 bytes each) */
    CHECK_STR(out, "??");
    stock_chart_clean_symbol("A\tB\nC\x7f", out, sizeof(out));          /* control characters */
    CHECK_STR(out, "A?B?C?");
    stock_chart_clean_symbol("\xF0\x9F\x98\x80", out, sizeof(out));     /* an emoji (4 bytes) */
    CHECK_STR(out, "?");
    stock_chart_clean_symbol("\xFF\xFE", out, sizeof(out));             /* bytes that are no UTF-8 at all */
    CHECK_STR(out, "??");
    stock_chart_clean_symbol("\x80\x80", out, sizeof(out));             /* continuation bytes with no lead: dropped */
    CHECK_STR(out, "");

    /* cut to the buffer */
    stock_chart_clean_symbol("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789", out, sizeof(out));
    CHECK_INT(strlen(out), STOCK_CHART_SYMBOL_MAX - 1);
    char tiny[4];
    stock_chart_clean_symbol("ABCDEFG", tiny, sizeof(tiny));
    CHECK_STR(tiny, "ABC");
    char one[1] = { 'x' };
    stock_chart_clean_symbol("ABC", one, sizeof(one));
    CHECK_INT(one[0], 0);
    stock_chart_clean_symbol("ABC", NULL, 0);                           /* must not crash */

    /* every byte value: the result is printable ASCII, whatever went in */
    for (int b = 1; b < 256; b++)
    {
        char in[4] = { 'A', (char)b, 'Z', 0 };
        stock_chart_clean_symbol(in, out, sizeof(out));
        for (const char *p = out; *p; p++)
            CHECK((unsigned char)*p >= 0x20 && (unsigned char)*p <= 0x7E);
    }
}

/* ------------------------------------------------------------------ scaling a series into the fixed range of the chart */

static int distinct(const int32_t *p, uint32_t n)
{
    int d = 0;

    for (uint32_t i = 0; i < n; i++)
    {
        bool seen = false;
        for (uint32_t j = 0; j < i; j++)
            seen = seen || p[j] == p[i];
        d += !seen;
    }
    return d;
}

static void span_of(const int32_t *p, uint32_t n, int32_t *lo, int32_t *hi)
{
    *lo = *hi = p[0];
    for (uint32_t i = 1; i < n; i++)
    {
        if (p[i] < *lo) *lo = p[i];
        if (p[i] > *hi) *hi = p[i];
    }
}

static void test_normalize(void)
{
    int32_t out[STOCK_CHART_POINTS_MAX];
    int32_t lo, hi;

    CHECK(!stock_chart_normalize(NULL, 5, out));
    CHECK(!stock_chart_normalize((double[]){ 1, 2 }, 2, NULL));
    CHECK(!stock_chart_normalize((double[]){ 1 }, 1, out));
    CHECK(!stock_chart_normalize((double[]){ 1, 2 }, 0, out));
    CHECK(!stock_chart_normalize((double[]){ 1, NAN }, 2, out));
    CHECK(!stock_chart_normalize((double[]){ INFINITY, 1 }, 2, out));
    CHECK(!stock_chart_normalize((double[]){ 1, -INFINITY }, 2, out));

    /* the axis of the design: [min - pad, max + pad], pad = max(range / 8, max / 100). For the gold of the design (4146.73 .. 4237.26) the
     * pad is 42.37, the minimum sits at 42.37 / 175.27 of the height and the maximum at the mirror of it */
    {
        const double gold[] = { 4146.73, 4200.00, 4237.26 };
        CHECK(stock_chart_normalize(gold, 3, out));
        CHECK_INT(out[0], 2417);
        CHECK_INT(out[2], 7583);
        CHECK(out[1] > out[0] && out[1] < out[2]);
    }

    /* defect 2: a price with decimals gives a real curve. The old code gave the chart (int32_t)price: 1.08, 1.09, 1.07 ... were 1 1 1 */
    {
        const double eur[] = { 1.0800, 1.0850, 1.0790, 1.0910, 1.0960, 1.0820, 1.0750, 1.0880 };
        CHECK(stock_chart_normalize(eur, 8, out));
        CHECK_INT(distinct(out, 8), 8);                         /* eight prices, eight heights */
        span_of(out, 8, &lo, &hi);
        CHECK(hi - lo > 4000);                                  /* a real curve, not a line */
        for (int i = 0; i < 8; i++)                             /* and in the order of the prices */
            for (int j = 0; j < 8; j++)
                CHECK((eur[i] < eur[j]) == (out[i] < out[j]));
    }
    {
        const double cheap[] = { 0.12, 0.13, 0.11, 0.14, 0.12, 0.15, 0.13 };
        CHECK(stock_chart_normalize(cheap, 7, out));
        CHECK_INT(distinct(out, 7), 5);                         /* 0.11 .. 0.15: five prices */
        span_of(out, 7, &lo, &hi);
        CHECK(hi - lo > 4000);
    }
    {
        const double dust[] = { 0.00001234, 0.00001301, 0.00001198, 0.00001250 };      /* a price the old code read as 0 */
        CHECK(stock_chart_normalize(dust, 4, out));
        CHECK_INT(distinct(out, 4), 4);
        span_of(out, 4, &lo, &hi);
        CHECK(hi - lo > 3000);
    }
    {
        const double big[] = { 100000.12, 100250.50, 99880.00, 100410.75 };
        CHECK(stock_chart_normalize(big, 4, out));
        CHECK_INT(distinct(out, 4), 4);
        span_of(out, 4, &lo, &hi);
        CHECK(hi - lo > 1500);                                  /* the margin of 1 % of the price keeps a calm series from filling the box */
        for (int i = 0; i < 4; i++)
            CHECK(out[i] >= 0 && out[i] <= STOCK_CHART_SCALE);
    }

    /* flat series: all equal, inside the box (the pad of a percent of the price keeps it off the edges) */
    {
        const double flat[] = { 4230.10, 4230.10, 4230.10 };
        CHECK(stock_chart_normalize(flat, 3, out));
        CHECK(out[0] == out[1] && out[1] == out[2]);
        CHECK_INT(out[0], STOCK_CHART_SCALE / 2);
    }
    {
        const double zero[] = { 0.0, 0.0 };                     /* nothing to take a percent of: any margin, still in the middle */
        CHECK(stock_chart_normalize(zero, 2, out));
        CHECK_INT(out[0], STOCK_CHART_SCALE / 2);
        const double neg[] = { -5.0, -5.0, -5.0 };
        CHECK(stock_chart_normalize(neg, 3, out));
        CHECK(out[0] > 0 && out[0] < STOCK_CHART_SCALE);
    }

    /* negative prices (a future that went below zero) and a series that crosses zero */
    {
        const double cross[] = { -37.63, -10.0, 5.5, 12.25, -3.0 };
        CHECK(stock_chart_normalize(cross, 5, out));
        CHECK_INT(distinct(out, 5), 5);
        for (int i = 0; i < 5; i++)
            for (int j = 0; j < 5; j++)
                CHECK((cross[i] < cross[j]) == (out[i] < out[j]));
    }

    /* random series of every size and scale: always inside the range, order kept, extremes apart by more than the margin */
    srand(20261220);
    for (int round = 0; round < 3000; round++)
    {
        const uint32_t n = 2 + (uint32_t)(rand() % (STOCK_CHART_POINTS_MAX - 1));
        const double scale = pow(10.0, (rand() % 14) - 5);     /* 1e-5 .. 1e8 */
        const double base = (rand() % 3 == 0 ? -1.0 : 1.0) * scale * (1 + rand() % 100);
        double p[STOCK_CHART_POINTS_MAX];

        for (uint32_t i = 0; i < n; i++)
            p[i] = base + scale * ((rand() % 2001) - 1000) / 100.0;
        CHECK(stock_chart_normalize(p, n, out));
        for (uint32_t i = 0; i < n; i++)
        {
            CHECK(out[i] >= 0 && out[i] <= STOCK_CHART_SCALE);
            for (uint32_t j = 0; j < n; j++)
                if (p[i] < p[j])
                    CHECK(out[i] <= out[j]);
        }
        span_of(out, n, &lo, &hi);
        double mn = p[0], mx = p[0];
        for (uint32_t i = 1; i < n; i++)
        {
            if (p[i] < mn) mn = p[i];
            if (p[i] > mx) mx = p[i];
        }
        if (mx > mn && (mx - mn) / fmax(fabs(mx), 1e-300) > 1e-6)
            CHECK(hi > lo);
    }
}

/* ------------------------------------------------------------------ what the box shows */

/* The series of the design images: the last two prices decide the texts (the shape of the curve is the bench's business). */
static void series_with_tail(double *p, uint32_t n, double prev, double last)
{
    for (uint32_t i = 0; i < n; i++)
        p[i] = prev - 60.0 + (double)i * 1.1 + ((i % 3) ? 2.0 : -1.5);
    p[n - 2] = prev;
    p[n - 1] = last;
}

static void test_view(void)
{
    stock_chart_view_t v;
    double p[50];

    /* the three states of the design with data (SPEC 8.7: stock_chart_s, _down, _flat) */
    series_with_tail(p, 50, 4223.20, 4235.60);
    stock_chart_view("XAU", true, p, 50, &v);
    CHECK(v.has_data);
    CHECK_STR(v.symbol, "XAU");
    CHECK_STR(v.price, "4235.60");
    CHECK_STR(v.diff, "+12.40  (+0.29%)");
    CHECK(v.arrow == STOCK_ARROW_UP);
    CHECK_INT(v.point_count, 50);

    series_with_tail(p, 50, 4223.20, 4211.80);
    stock_chart_view("XAU", true, p, 50, &v);
    CHECK_STR(v.price, "4211.80");
    CHECK_STR(v.diff, "-11.40  (-0.27%)");
    CHECK(v.arrow == STOCK_ARROW_DOWN);

    series_with_tail(p, 50, 4230.10, 4230.10);
    stock_chart_view("XAU", true, p, 50, &v);
    CHECK_STR(v.price, "4230.10");
    CHECK_STR(v.diff, "+0.00  (+0.00%)");
    CHECK(v.arrow == STOCK_ARROW_NONE);                         /* defect 6: no arrow, and no "-" in the icon font */

    /* defect 3: no data. The symbol and "1D" stay, the variation says "No data", the price is two en dashes, no arrow, no curve */
    stock_chart_view("XAU", false, NULL, 0, &v);
    CHECK(!v.has_data);
    CHECK_STR(v.symbol, "XAU");
    CHECK_STR(v.price, "\xE2\x80\x93\xE2\x80\x93");
    CHECK_STR(v.diff, "No data");
    CHECK(v.arrow == STOCK_ARROW_NONE);
    CHECK_INT(v.point_count, 0);
    /* no example texts of the old widget, whatever goes in */
    CHECK(strstr(v.symbol, "SYMBL") == NULL && strstr(v.price, "$") == NULL && strstr(v.diff, "1 240") == NULL);
    stock_chart_view("XAU", true, p, 1, &v);                    /* one price is no series */
    CHECK(!v.has_data);
    CHECK_STR(v.diff, "No data");
    stock_chart_view("XAU", true, p, 0, &v);
    CHECK(!v.has_data);
    stock_chart_view("XAU", true, NULL, 50, &v);
    CHECK(!v.has_data);
    stock_chart_view("XAU", false, p, 50, &v);                  /* "has_data" false wins over numbers that happen to be there */
    CHECK(!v.has_data);
    CHECK_STR(v.price, "\xE2\x80\x93\xE2\x80\x93");
    p[10] = NAN;                                                /* a price that is not a number: nothing is drawn from it */
    stock_chart_view("XAU", true, p, 50, &v);
    CHECK(!v.has_data);
    CHECK_STR(v.diff, "No data");
    CHECK_INT(v.point_count, 0);
    stock_chart_view(NULL, false, NULL, 0, &v);                 /* no symbol setting at all */
    CHECK_STR(v.symbol, "");

    /* the symbol on the label is the cleaned one */
    series_with_tail(p, 50, 10.0, 11.0);
    stock_chart_view("EUR\xE2\x82\xAC", true, p, 50, &v);
    CHECK_STR(v.symbol, "EUR?");

    /* only the last 50 prices count */
    {
        double q[120];
        for (int i = 0; i < 120; i++)
            q[i] = 100.0 + i;                                   /* rising, the last two are 218 and 219 */
        stock_chart_view("X", true, q, 120, &v);
        CHECK_INT(v.point_count, 50);
        CHECK_STR(v.price, "219.00");
        CHECK_STR(v.diff, "+1.00  (+0.46%)");
        int32_t direct[50];
        CHECK(stock_chart_normalize(q + 70, 50, direct));
        CHECK(memcmp(direct, v.points, sizeof(direct)) == 0);
    }

    /* fewer than 50 prices: all of them, the chart gets as many points */
    {
        double q[7] = { 5.0, 5.5, 5.25, 6.0, 5.75, 6.5, 6.25 };
        stock_chart_view("X", true, q, 7, &v);
        CHECK_INT(v.point_count, 7);
        CHECK_STR(v.price, "6.25");
        CHECK_STR(v.diff, "-0.25  (-3.85%)");
        CHECK(v.arrow == STOCK_ARROW_DOWN);
        double two[2] = { 1.0, 1.5 };
        stock_chart_view("X", true, two, 2, &v);
        CHECK_INT(v.point_count, 2);
        CHECK_STR(v.diff, "+0.50  (+50.00%)");
    }

    /* defect 2 again, on the texts: a price of 1.08 is "1.08" and its move is a move */
    {
        double q[3] = { 1.0800, 1.0750, 1.0880 };
        stock_chart_view("EURUSD", true, q, 3, &v);
        CHECK_STR(v.price, "1.09");                             /* "%.2f" of 1.088 */
        CHECK_STR(v.diff, "+0.01  (+1.21%)");
        CHECK(v.arrow == STOCK_ARROW_UP);
    }

    /* the arrow follows what is WRITTEN */
    {
        double q[2] = { 100.000, 100.004 };                     /* +0.004: reads +0.00 (+0.00%) */
        stock_chart_view("X", true, q, 2, &v);
        CHECK_STR(v.diff, "+0.00  (+0.00%)");
        CHECK(v.arrow == STOCK_ARROW_NONE);
        q[1] = 99.996;                                          /* -0.004: "-0.00" is never printed */
        stock_chart_view("X", true, q, 2, &v);
        CHECK_STR(v.diff, "+0.00  (+0.00%)");
        CHECK(v.arrow == STOCK_ARROW_NONE);
        double r[2] = { 0.0012, 0.0013 };                       /* 0.00 in money, +8.33 % in percent: an arrow */
        stock_chart_view("X", true, r, 2, &v);
        CHECK_STR(v.diff, "+0.00  (+8.33%)");
        CHECK(v.arrow == STOCK_ARROW_UP);
        r[1] = 0.0011;
        stock_chart_view("X", true, r, 2, &v);
        CHECK_STR(v.diff, "+0.00  (-8.33%)");
        CHECK(v.arrow == STOCK_ARROW_DOWN);
        double z[2] = { -0.001, -0.001 };                       /* "-0.00" as a price */
        stock_chart_view("X", true, z, 2, &v);
        CHECK_STR(v.price, "0.00");
        double o[2] = { 0.0, 3.0 };                             /* a previous price of 0: the percentage is 0, not an infinity */
        stock_chart_view("X", true, o, 2, &v);
        CHECK_STR(v.diff, "+3.00  (+0.00%)");
        CHECK(v.arrow == STOCK_ARROW_UP);
    }

    /* the widest texts of the design fit their buffers: BTCUSD, +-9999.99 (+-99.99%), 123456.78 */
    {
        double q[3] = { 100.0, 100.0, 123456.78 };
        stock_chart_view("BTCUSD", true, q, 3, &v);
        CHECK_STR(v.price, "123456.78");
        double w[2] = { 120000.0, 100000.0 };
        stock_chart_view("BTCUSD", true, w, 2, &v);
        CHECK_STR(v.diff, "-20000.00  (-16.67%)");
    }

    /* absurd numbers: texts are cut to their buffer, never past it, never "inf" or "nan" in a label */
    {
        double q[2] = { 1e-300, 1e9 };
        stock_chart_view("X", true, q, 2, &v);
        CHECK(strlen(v.diff) < sizeof(v.diff) && strlen(v.price) < sizeof(v.price));
        CHECK(v.diff[0] == '+');
    }
    srand(7);
    for (int round = 0; round < 2000; round++)
    {
        double q[3];
        for (int i = 0; i < 3; i++)
            q[i] = ((rand() % 2) ? 1 : -1) * pow(10.0, (rand() % 19) - 9) * (rand() % 1000) / 7.0;
        stock_chart_view("X", true, q, 3, &v);
        CHECK(strstr(v.diff, "nan") == NULL && strstr(v.diff, "inf") == NULL && strstr(v.price, "nan") == NULL);
        CHECK(strstr(v.diff, "-0.00  ") == NULL);
        if (v.has_data)
            CHECK(v.arrow == STOCK_ARROW_NONE || v.diff[0] == '+' || v.diff[0] == '-');
    }
}

/* ------------------------------------------------------------------ under the line */

static void test_hatch(void)
{
    CHECK_INT(stock_chart_hatch_first(16, 20, 16), 16);         /* the origin itself is a column */
    CHECK_INT(stock_chart_hatch_first(17, 25, 16), 20);
    CHECK_INT(stock_chart_hatch_first(19, 25, 16), 20);
    CHECK_INT(stock_chart_hatch_first(20, 25, 16), 20);
    CHECK_INT(stock_chart_hatch_first(21, 24, 16), 24);         /* none in [21, 24): returns x_to */
    CHECK_INT(stock_chart_hatch_first(21, 23, 16), 23);
    CHECK_INT(stock_chart_hatch_first(21, 21, 16), 21);
    CHECK_INT(stock_chart_hatch_first(3, 10, 16), 4);           /* left of the origin: same phase */
    CHECK_INT(stock_chart_hatch_first(-3, 10, 16), 0);

    /* every column of the chart is drawn once, by one segment, whatever the way the 50 points cut the width (LVGL: x_i = w * i / 49) */
    const int widths[] = { 268, 368, 308, 748, 99, 50, 51 };
    const int counts[] = { 50, 50, 50, 50, 50, 7, 2 };
    for (size_t k = 0; k < sizeof(widths) / sizeof(widths[0]); k++)
    {
        const int w = widths[k], n = counts[k], origin = 16;
        int hits[1000] = { 0 };
        int total = 0;

        for (int i = 1; i < n; i++)
        {
            const int x1 = origin + (w * (i - 1)) / (n - 1), x2 = origin + (w * i) / (n - 1);

            for (int x = stock_chart_hatch_first(x1, x2, origin); x < x2; x += STOCK_CHART_HATCH_STEP)
            {
                hits[x - origin]++;
                total++;
            }
        }
        for (int x = 0; x < w; x++)
            CHECK_INT(hits[x], x % STOCK_CHART_HATCH_STEP == 0 ? 1 : 0);
        CHECK_INT(total, (w + STOCK_CHART_HATCH_STEP - 1) / STOCK_CHART_HATCH_STEP);
    }
    /* "about 92 columns in M" (368 / 4) and 67 in S (268 / 4) */
    {
        int cols = 0;
        for (int i = 1; i < 50; i++)
        {
            const int x1 = (368 * (i - 1)) / 49, x2 = (368 * i) / 49;
            for (int x = stock_chart_hatch_first(x1, x2, 0); x < x2; x += STOCK_CHART_HATCH_STEP)
                cols++;
        }
        CHECK_INT(cols, 92);
    }

    /* the line at a column: linear, rounded to the nearest pixel */
    CHECK_INT(stock_chart_line_y(10, 10, 100, 20, 110), 100);
    CHECK_INT(stock_chart_line_y(15, 10, 100, 20, 110), 105);
    CHECK_INT(stock_chart_line_y(14, 10, 100, 20, 110), 104);
    CHECK_INT(stock_chart_line_y(15, 10, 100, 20, 100), 100);               /* flat */
    CHECK_INT(stock_chart_line_y(15, 10, 100, 20, 90), 95);                 /* rising on screen: y decreases */
    CHECK_INT(stock_chart_line_y(11, 10, 100, 20, 90), 99);
    CHECK_INT(stock_chart_line_y(12, 10, 100, 15, 101), 100);               /* 100.4 -> 100 */
    CHECK_INT(stock_chart_line_y(13, 10, 100, 15, 101), 101);               /* 100.6 -> 101 */
    CHECK_INT(stock_chart_line_y(7, 7, 33, 7, 50), 33);                     /* a segment of one column */
    CHECK_INT(stock_chart_line_y(20, 10, 100, 20, 110), 110);               /* the end point */
}

int main(void)
{
    test_class();
    test_layout();
    test_anchors();
    test_clean_symbol();
    test_normalize();
    test_view();
    test_hatch();
    printf("stock_chart_model: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
