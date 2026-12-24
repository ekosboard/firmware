/* Width of the 12 h texts with the real fonts and the text measure of LVGL 9.2.2 (kerning included), against the room each place has:
 *   - the hours of the calendar list: a label 80 px wide (Regular 18);
 *   - the side bar: icon 16 + gap 5 + the time in Regular 16 inside the 80 px of the bar: only the compact form ("12:00p") fits;
 *   - the time of a block of the week view (Bold 16 in L, Bold 14 in M): the column minus 14 px, the full form from 704 px of box
 *     and the compact one below;
 *   - the weather header (title in Bold 18 on the left, time in Regular 18 on the right, boxes from 200 px).
 * Every minute of the day is measured. Prints the widest text of each place and exits 1 when a place that was meant to hold its
 * form does not. */
#include <stdio.h>
#include <string.h>
#include "lvgl.h"
#include "time_format.h"
#include "font.h"

static int g_failed;
#define CHECK(cond, ...) do { if (!(cond)) { g_failed++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int width(const lv_font_t *f, const char *t) { return (int)lv_text_get_width(t, (uint32_t)strlen(t), f, 0); }

/* the widest text of the day in a format, and when it is */
static int widest(const lv_font_t *f, time_format_t fmt, bool compact, char *which, size_t n)
{
    int max = 0;
    for (int h = 0; h < 24; h++)
        for (int m = 0; m < 60; m++)
        {
            char t[TIME_FORMAT_BUF];
            if (compact)
                time_format_hm_compact(t, sizeof t, h, m, fmt);
            else
                time_format_hm(t, sizeof t, h, m, fmt);
            const int w = width(f, t);
            if (w > max)
            {
                max = w;
                snprintf(which, n, "%s", t);
            }
        }
    return max;
}

int main(void)
{
    lv_init();
    char which[16], which24[16];

    /* the calendar list */
    int w12 = widest(&roboto_reg_18, TIME_FORMAT_12H, false, which, sizeof which);
    int w24 = widest(&roboto_reg_18, TIME_FORMAT_24H, false, which24, sizeof which24);
    printf("calendar list (Regular 18, label 80 px): 24 h %d px (%s), 12 h %d px (%s)\n", w24, which24, w12, which);
    CHECK(w12 <= 80, "the 12 h hours do not fit the 80 px label: %d", w12);

    /* the side bar */
    int c12 = widest(&roboto_reg_16, TIME_FORMAT_12H, true, which, sizeof which);
    int f12 = widest(&roboto_reg_16, TIME_FORMAT_12H, false, which24, sizeof which24);
    int c24 = widest(&roboto_reg_16, TIME_FORMAT_24H, true, which24, sizeof which24);
    printf("side bar (Regular 16, 80 px, icon 16 + gap 5): 24 h %d, 12 h compact %d (%s), 12 h full %d -> total %d / %d / %d\n",
            c24, c12, which, f12, 21 + c24, 21 + c12, 21 + f12);
    CHECK(21 + c12 <= 80, "the compact 12 h time does not fit the side bar: %d", 21 + c12);
    CHECK(21 + f12 > 80, "the full 12 h time fits the side bar: the compact form is not needed any more");

    /* the week view */
    static const int boxes[] = { 480, 560, 640, 703, 704, 780 };
    for (unsigned i = 0; i < sizeof boxes / sizeof boxes[0]; i++)
    {
        const bool big = boxes[i] >= 704;
        const lv_font_t *f = big ? &roboto_bold_16 : &roboto_bold_14;
        const int avail = (boxes[i] - 32) / 7 - 14;
        int full = widest(f, TIME_FORMAT_12H, false, which, sizeof which);
        int comp = widest(f, TIME_FORMAT_12H, true, which24, sizeof which24);
        printf("week view %d px (Bold %d, text room %d): 12 h full %d (%s), compact %d (%s)\n", boxes[i], big ? 16 : 14, avail, full, which, comp, which24);
        CHECK(full <= avail || comp <= avail, "week %d: neither the full (%d) nor the compact (%d) 12 h time fits %d px", boxes[i], full, comp, avail);
    }

    /* the weather header */
    static const char *const titles[] = { "TODAY", "TOMORROW", "WEEK" };
    int wfull = widest(&roboto_reg_18, TIME_FORMAT_12H, false, which, sizeof which);
    int wcomp = widest(&roboto_reg_18, TIME_FORMAT_12H, true, which24, sizeof which24);
    for (unsigned i = 0; i < 3; i++)
    {
        const int tw = width(&roboto_bold_18, titles[i]);
        const int need_full = 15 + tw + 12 + wfull + 16, need_comp = 15 + tw + 12 + wcomp + 16;       /* title x, gap, right inset */
        printf("weather header, title %s (%d px): 12 h full %d needs a box of %d px, compact %d needs %d px (smallest box 200)\n",
                titles[i], tw, wfull, need_full, wcomp, need_comp);
        CHECK(need_comp <= 200, "weather %s: even the compact time does not fit 200 px", titles[i]);
    }
    printf("measure: %d failures\n", g_failed);
    return g_failed ? 1 : 0;
}
