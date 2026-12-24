#include "weather_view.h"
#include "font.h"
#include "icons.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

/* ---------------------------------------------------------------------------------------------------------------
 * STYLE. The design of SPEC 8.3 (round 4, `weather_*` images), as numbers: positions are from the top-left corner of
 * the widget, in pixels; the rule and the time are tied to the left and right edges, so a box wider than the
 * reference only lengthens the rule and moves the time and the chance of rain; nothing is scaled. Two classes: M
 * (400x240 or more in both directions) and S (anything smaller, down to 200x160).
 * ------------------------------------------------------------------------------------------------------------- */

#define BIG_MIN_W           400
#define BIG_MIN_H           240

#define MARGIN              16      /* the rule and the time are 16 px from the edges */
#define RULE_Y              44
#define RULE_H              2
#define HEADER_Y            15      /* the title and the time */
#define TITLE_X_DAY         15
#define TITLE_X_WEEK        16
#define TIME_RIGHT          16

#define FONT_TITLE          (&roboto_bold_18)
#define FONT_TIME           (&roboto_reg_18)
#define FONT_ARROW          (&symbol_nerdfont_22)
#define FONT_RANGE          (&roboto_bold_22)
#define NODATA_TEXT         "No data"
#define NODASH              "\xE2\x80\x93\xE2\x80\x93"      /* two en dashes, in place of a number */

/* Today and tomorrow. */
typedef struct {
    bool                big;
    const lv_font_t     *icon_font;
    int                 icon_cy;            /* the glyph is centred on this line, whatever its height */
    const lv_font_t     *temp_font;
    int                 temp_x, temp_y;
    int                 row_y;              /* the line of the high and the low (the text; the arrows are 2 px lower) */
    const lv_font_t     *nodata_font;       /* "No data" */
    int                 nodata_x, nodata_y;
} day_class_t;

#define DAY_ICON_LEFT       16              /* the left edge of the glyph (not of its box) */
#define RANGE_X             17              /* the first arrow */
#define RANGE_GAP_ARROW     5               /* arrow box to its value */
#define RANGE_GAP_VALUES    20              /* end of the high to the second arrow */
#define POP_RIGHT           15              /* M only: the chance of rain, tied to the right edge */
#define POP_ICON_GAP        2

static const day_class_t DAY_S = {
    .big = false, .icon_font = &symbol_nerdfont_48, .icon_cy = 84, .temp_font = &roboto_bold_48, .temp_x = 74, .temp_y = 54,
    .row_y = 121, .nodata_font = &roboto_reg_22, .nodata_x = 14, .nodata_y = 121,
};
static const day_class_t DAY_M = {
    .big = true, .icon_font = &symbol_nerdfont_128, .icon_cy = 118, .temp_font = &roboto_bold_96, .temp_x = 156, .temp_y = 39,
    .row_y = 199, .nodata_font = &roboto_reg_28, .nodata_x = 158, .nodata_y = 146,
};
#define DAY_COND_FONT       (&roboto_reg_28)    /* M: the condition, under the temperature */
#define DAY_COND_X          158
#define DAY_COND_Y          146
#define DAY_POP_FONT        (&roboto_reg_22)

/* The week: one column per day. */
typedef struct {
    bool                big;
    int                 pitch;
    int                 days;
    int                 name_y;
    const lv_font_t     *icon_font;
    int                 icon_cy;
    int                 max_y;
    const lv_font_t     *min_font;
    int                 min_y;
    const lv_font_t     *nodata_icon_font;  /* no data: the icon, then the words on its right */
    int                 nodata_icon_cy;
    const lv_font_t     *nodata_font;
} week_class_t;

#define WEEK_NAME_FONT      (&roboto_bold_18)
#define WEEK_MAX_FONT       (&roboto_bold_22)
#define WEEK_NODATA_GAP     14

static const week_class_t WEEK_S = {
    .big = false, .pitch = 56, .days = 3, .name_y = 50, .icon_font = &symbol_nerdfont_28, .icon_cy = 88, .max_y = 103,
    .min_font = &roboto_reg_18, .min_y = 128,
    .nodata_icon_font = &symbol_nerdfont_48, .nodata_icon_cy = 96, .nodata_font = &roboto_reg_22,
};
static const week_class_t WEEK_M = {
    .big = true, .pitch = 52, .days = 7, .name_y = 64, .icon_font = &symbol_nerdfont_48, .icon_cy = 124, .max_y = 163,
    .min_font = &roboto_reg_22, .min_y = 193,
    .nodata_icon_font = &symbol_nerdfont_64, .nodata_icon_cy = 120, .nodata_font = &roboto_reg_28,
};

/* ---------------------------------------------------------------------------------------------------------------
 * Small helpers
 * ------------------------------------------------------------------------------------------------------------- */

static const char *const WEEKDAY[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };

/* OpenWeatherMap code ("10d") -> glyph. The table of day_weather, plus the moon for a clear night; the other night
 * codes take the icon of the day; a code that is not one of these (or none) is "few clouds", as in day_weather. */
static const char *icon_glyph(const char *code)
{
    if (code == NULL || strlen(code) != 3)
        return ICON_WEATHER_FEW_CLOUDS;
    bool night = code[2] == 'n';
    switch ((code[0] - '0') * 10 + (code[1] - '0'))
    {
        case 1:  return night ? ICON_WEATHER_MOON_CRESCENT : ICON_WEATHER_SUNNY;
        case 2:  return ICON_WEATHER_FEW_CLOUDS;
        case 3:  return ICON_WEATHER_SCATTERED_CLOUDS;
        case 4:  return ICON_WEATHER_BROKEN_CLOUDS;
        case 9:  return ICON_WEATHER_SHOWER_RAIN;
        case 10: return ICON_WEATHER_RAIN;
        case 11: return ICON_WEATHER_THUNDERSTORM;
        case 13: return ICON_WEATHER_SNOW;
        case 50: return ICON_WEATHER_MIST;
        default: return ICON_WEATHER_FEW_CLOUDS;
    }
}

/* The next character of a string of ours (UTF-8, 1 to 4 bytes); *s moves past it. */
static uint32_t next_char(const char **s)
{
    const unsigned char *u = (const unsigned char *)*s;
    uint32_t c;
    int n;
    if (u[0] < 0x80)
    {
        c = u[0];
        n = 1;
    }
    else if ((u[0] & 0xE0) == 0xC0)
    {
        c = ((uint32_t)(u[0] & 0x1F) << 6) | (u[1] & 0x3F);
        n = 2;
    }
    else if ((u[0] & 0xF0) == 0xE0)
    {
        c = ((uint32_t)(u[0] & 0x0F) << 12) | ((uint32_t)(u[1] & 0x3F) << 6) | (u[2] & 0x3F);
        n = 3;
    }
    else
    {
        c = ((uint32_t)(u[0] & 0x07) << 18) | ((uint32_t)(u[1] & 0x3F) << 12) | ((uint32_t)(u[2] & 0x3F) << 6) | (u[3] & 0x3F);
        n = 4;
    }
    *s += n;
    return c;
}

static int text_width(const lv_font_t *font, const char *txt)
{
    lv_point_t size;
    lv_text_get_size(&size, txt, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x;
}

static lv_obj_t *text_at(lv_obj_t *root, const lv_font_t *font, const char *txt, int x, int y)
{
    lv_obj_t *l = lv_label_create(root);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, font, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_pos(l, x, y);
    return l;
}

/* Tied to the right edge: `inset` pixels between the text and the edge of the box. */
static lv_obj_t *text_right(lv_obj_t *root, const lv_font_t *font, const char *txt, int box_w, int inset, int y)
{
    return text_at(root, font, txt, box_w - inset - text_width(font, txt), y);
}

/* The ink of a text, from the left of its label: where the first mark starts and where the last one ends. */
static void ink_extent(const lv_font_t *font, const char *txt, int *ink0, int *ink1)
{
    int pen = 0;
    bool any = false;
    *ink0 = 0;
    *ink1 = 0;
    for (const char *p = txt; *p != '\0';)
    {
        uint32_t c = next_char(&p);
        const char *q = p;
        uint32_t next = (*q != '\0') ? next_char(&q) : 0;
        lv_font_glyph_dsc_t g;
        if (!lv_font_get_glyph_dsc(font, &g, c, next))
            continue;
        if (g.box_w > 0)
        {
            if (!any || pen + g.ofs_x < *ink0)
                *ink0 = pen + g.ofs_x;
            if (!any || pen + g.ofs_x + g.box_w > *ink1)
                *ink1 = pen + g.ofs_x + g.box_w;
            any = true;
        }
        pen += g.adv_w;
    }
}

/* The ink of the text is centred on cx (as the design does: "Thu" and "9" have different margins), the half pixel
 * going to the right. A text wider than the column still never wraps: it spreads on both sides. */
static lv_obj_t *text_centred(lv_obj_t *root, const lv_font_t *font, const char *txt, int cx, int y)
{
    int ink0, ink1;
    ink_extent(font, txt, &ink0, &ink1);
    return text_at(root, font, txt, (2 * cx - (ink0 + ink1) + 1) / 2, y);
}

/* Icons are placed by their ink, not by their box: the glyphs of the font are of very different heights, and the
 * design centres each of them on a line (`cy`). Where the ink is inside the label comes from the glyph itself. */
typedef struct {
    int adv;            /* width of the label (the advance of the glyph) */
    int ofs_x;          /* the ink starts this far from the left of the label */
    int top;            /* ... and this far from the top */
    int height;         /* height of the ink */
} ink_t;

static ink_t ink_of(const lv_font_t *font, const char *glyph)
{
    ink_t ink = { .adv = font->line_height, .ofs_x = 0, .top = 0, .height = font->line_height };      /* unknown glyph: the box */
    lv_font_glyph_dsc_t g;
    const char *rest = glyph;
    if (lv_font_get_glyph_dsc(font, &g, next_char(&rest), 0))
    {
        ink.adv = g.adv_w;
        ink.ofs_x = g.ofs_x;
        ink.height = g.box_h;
        ink.top = font->line_height - font->base_line - g.box_h - g.ofs_y;
    }
    return ink;
}

/* The left edge of the ink is at `ink_left`. */
static lv_obj_t *icon_left(lv_obj_t *root, const lv_font_t *font, const char *glyph, int ink_left, int cy)
{
    ink_t k = ink_of(font, glyph);
    return text_at(root, font, glyph, ink_left - k.ofs_x, cy - k.top - k.height / 2);
}

/* The label (not the ink) is centred on cx. */
static lv_obj_t *icon_centred(lv_obj_t *root, const lv_font_t *font, const char *glyph, int cx, int cy)
{
    ink_t k = ink_of(font, glyph);
    return text_at(root, font, glyph, cx - k.adv / 2, cy - k.top - k.height / 2);
}

static lv_obj_t *rule(lv_obj_t *root, int box_w)
{
    lv_obj_t *r = lv_obj_create(root);
    lv_obj_remove_style_all(r);
    lv_obj_set_style_bg_color(r, lv_color_black(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_pos(r, MARGIN, RULE_Y);
    lv_obj_set_size(r, box_w - 2 * MARGIN, RULE_H);
    return r;
}

/* The title on the left, the time of the data on the right (none: no time), then the rule. In 12 h the time is the full "2:05 PM",
 * or the compact "2:05p" when the full one would come within TIME_GAP px of the title ("TOMORROW" in a 200 px box: 223 px are
 * needed, the compact form needs 197: measured by tests/host/render-time/measure.c). */
#define TIME_GAP            12
static void header(lv_obj_t *root, int box_w, const char *title, int title_x, const char *hhmm, const char *compact)
{
    text_at(root, FONT_TITLE, title, title_x, HEADER_Y);
    if (hhmm != NULL && hhmm[0] != '\0')
    {
        const char *shown = hhmm;
        if (compact != NULL && compact[0] != '\0' &&
                title_x + text_width(FONT_TITLE, title) + TIME_GAP + text_width(FONT_TIME, hhmm) + TIME_RIGHT > box_w)
            shown = compact;
        text_right(root, FONT_TIME, shown, box_w, TIME_RIGHT, HEADER_Y);
    }
    rule(root, box_w);
}

static void degrees(char *buf, size_t n, int value)
{
    snprintf(buf, n, "%d\xC2\xB0", value);
}

/* ---------------------------------------------------------------------------------------------------------------
 * Today and tomorrow
 * ------------------------------------------------------------------------------------------------------------- */

/* [up arrow] max   [down arrow] min, on the line `y`. The values are texts, so "--" fits the same place. */
static void range_row(lv_obj_t *root, int y, const char *max_txt, const char *min_txt)
{
    text_at(root, FONT_ARROW, ICON_SYSTEM_ARROW_UP, RANGE_X, y + 2);
    int max_x = RANGE_X + 22 + RANGE_GAP_ARROW;
    text_at(root, FONT_RANGE, max_txt, max_x, y);

    int min_icon_x = max_x + text_width(FONT_RANGE, max_txt) + RANGE_GAP_VALUES;
    text_at(root, FONT_ARROW, ICON_SYSTEM_ARROW_DOWN, min_icon_x, y + 2);
    text_at(root, FONT_RANGE, min_txt, min_icon_x + 22 + RANGE_GAP_ARROW, y);
}

static void build_day(lv_obj_t *root, const weather_view_model_t *m, const day_class_t *c)
{
    const weather_data_t *d = m->data;
    bool tomorrow = (m->kind == WEATHER_VIEW_TOMORROW);
    const char *title = tomorrow ? "TOMORROW" : "TODAY";
    int w = m->width;
    char hhmm[WEATHER_TIME_BUF] = "", compact[WEATHER_TIME_BUF] = "";
    char buf[16];

    if (d != NULL)
    {
        weather_data_observed_hhmm(d, time_format_current(), hhmm);
        weather_data_observed_hhmm_compact(d, time_format_current(), compact);
    }
    header(root, w, title, TITLE_X_DAY, hhmm, compact);

    if (d == NULL)
    {
        /* No data: the cloud with the arrow, two dashes, the words; M keeps the arrows of the range with dashes. */
        icon_left(root, c->icon_font, ICON_SYSTEM_CLOUD_DOWNLOAD_MD, DAY_ICON_LEFT, c->icon_cy);
        text_at(root, c->temp_font, NODASH, c->temp_x, c->temp_y);
        text_at(root, c->nodata_font, NODATA_TEXT, c->nodata_x, c->nodata_y);
        if (c->big)
            range_row(root, c->row_y, NODASH, NODASH);
        return;
    }

    const weather_day_t *day = &d->day[tomorrow ? 1 : 0];
    const char *code = tomorrow ? day->icon : d->now.icon;
    const char *word = tomorrow ? day->main : d->now.main;
    int temp = tomorrow ? day->temp_day : d->now.temp;

    icon_left(root, c->icon_font, icon_glyph(code), DAY_ICON_LEFT, c->icon_cy);
    degrees(buf, sizeof(buf), temp);
    text_at(root, c->temp_font, buf, c->temp_x, c->temp_y);

    if (c->big && word[0] != '\0')
        text_at(root, DAY_COND_FONT, word, DAY_COND_X, DAY_COND_Y);

    char hi[8], lo[8];
    snprintf(hi, sizeof(hi), "%d", day->temp_max);
    snprintf(lo, sizeof(lo), "%d", day->temp_min);
    range_row(root, c->row_y, hi, lo);

    if (c->big)
    {
        snprintf(buf, sizeof(buf), "%d %%", day->pop);
        int pop_x = w - POP_RIGHT - text_width(DAY_POP_FONT, buf);
        text_at(root, DAY_POP_FONT, buf, pop_x, c->row_y);
        text_at(root, FONT_ARROW, ICON_WEATHER_RAINDROPS, pop_x - 22 - POP_ICON_GAP, c->row_y + 2);   /* left of the text */
    }
}

/* ---------------------------------------------------------------------------------------------------------------
 * Week
 * ------------------------------------------------------------------------------------------------------------- */

static void build_week(lv_obj_t *root, const weather_view_model_t *m, const week_class_t *c)
{
    const weather_data_t *d = m->data;
    int w = m->width;
    char hhmm[WEATHER_TIME_BUF] = "", compact[WEATHER_TIME_BUF] = "";

    if (d != NULL)
    {
        weather_data_observed_hhmm(d, time_format_current(), hhmm);
        weather_data_observed_hhmm_compact(d, time_format_current(), compact);
    }
    header(root, w, "WEEK", TITLE_X_WEEK, hhmm, compact);

    if (d == NULL)
    {
        /* No data: the icon and the words, no column. */
        ink_t k = ink_of(c->nodata_icon_font, ICON_SYSTEM_CLOUD_DOWNLOAD_MD);
        icon_left(root, c->nodata_icon_font, ICON_SYSTEM_CLOUD_DOWNLOAD_MD, MARGIN, c->nodata_icon_cy);
        text_at(root, c->nodata_font, NODATA_TEXT, MARGIN + k.adv + WEEK_NODATA_GAP,
                c->nodata_icon_cy - c->nodata_font->line_height / 2);
        return;
    }

    int days = d->day_count < c->days ? d->day_count : c->days;
    for (int i = 0; i < days; i++)
    {
        const weather_day_t *day = &d->day[i];
        int cx = MARGIN + c->pitch * i + c->pitch / 2;
        char buf[16];

        time_t t = (time_t)day->local_time;
        struct tm tm;
        const char *name = (gmtime_r(&t, &tm) != NULL) ? WEEKDAY[tm.tm_wday % 7] : "";
        text_centred(root, WEEK_NAME_FONT, name, cx, c->name_y);

        icon_centred(root, c->icon_font, icon_glyph(day->icon), cx, c->icon_cy);

        degrees(buf, sizeof(buf), day->temp_max);
        text_centred(root, WEEK_MAX_FONT, buf, cx, c->max_y);
        degrees(buf, sizeof(buf), day->temp_min);
        text_centred(root, c->min_font, buf, cx, c->min_y);
    }
}

/* ---------------------------------------------------------------------------------------------------------------
 * Public
 * ------------------------------------------------------------------------------------------------------------- */

void weather_view_create(weather_view_t *view, lv_obj_t *screen, int x, int y, int w, int h)
{
    lv_obj_t *root = lv_obj_create(screen);
    lv_obj_remove_style_all(root);                      /* a plain box: no border, no padding, transparent */
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(root, x, y);
    lv_obj_set_size(root, w, h);
    lv_obj_set_style_text_color(root, lv_color_black(), LV_PART_MAIN | LV_STATE_DEFAULT);
    view->root = root;
}

void weather_view_render(weather_view_t *view, const weather_view_model_t *model)
{
    if (view == NULL || view->root == NULL || model == NULL)
        return;

    weather_view_model_t m = *model;
    if (m.data != NULL && (!m.data->valid || m.data->day_count < 2))
        m.data = NULL;

    bool big = (m.width >= BIG_MIN_W && m.height >= BIG_MIN_H);

    lv_obj_clean(view->root);
    if (m.kind == WEATHER_VIEW_WEEK)
        build_week(view->root, &m, big ? &WEEK_M : &WEEK_S);
    else
        build_day(view->root, &m, big ? &DAY_M : &DAY_S);
}
