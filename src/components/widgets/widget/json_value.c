/* json_value: up to four values read from JSON documents served over HTTP(S) (Home Assistant, ESPHome web_server, a home
 * API), each with a label, an address, a path in the document and a unit.
 *
 * The decisions (settings, which addresses are requested, the text of a value, the states) are in
 * widget_utils/json_value_logic.c and the reader of the path in widget_utils/json_path.c, both tested on the host
 * (tests/host/run-json.sh). This file holds the request, the memory and the drawing:
 *   - DATA: widget_json_value_update_data() builds the plan, requests each distinct address once, reads the lines and fills
 *     json_value_t (the text of each row). It never draws.
 *   - VIEW: view_render() draws a json_value_t, and only that. Restyle the widget there.
 *
 * Secrets: the addresses (they can carry a token) and the authorization setting are copied into a plan, used for the
 * request, wiped and freed. Nothing of them is logged, nor is a value (the log says counts, states and durations).
 *
 * Memory: the plan (about 4 KB) and the answer (64 KB at most) are in the external RAM; the internal RAM is what a TLS
 * session needs (the update is postponed when it is short, as the calendars do). The reader allocates nothing.
 *
 * Threads: update_data and the drawing run with the LVGL lock held (the callers take it); the request is made under it, as
 * google_calendar's is (one at a time, 10 s of timeout per step: four addresses that do not answer take a while). */
#include "widget.h"
#include "widget/json_value.h"
#include "widget_autogen.h"
#include "widget_config_list.h"
#include "widget_frame.h"
#include "HTTPS_request.h"
#include "font.h"
#include "lvgl.h"
#include "wifi.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "WIDGET_JSON_VALUE";

#define JV_PAD      8                   /* clear on every side of the box; the frame (4 px) is inside it */
#define JV_RULE     2                   /* the black rule between two rows */
#define JV_PILL_PAD_Y   6               /* the pill of a boolean: above and below the capital */
#define JV_PILL_PAD_X   12

static json_value_t s_child;

/* ================================================================================================================
 * VIEW: draws a json_value_t, as design/SPEC.md 8.10 says. No request, no setting, no decision about a value.
 *
 * One rule for every box size, "the step": the largest of seven steps (the sizes of the value and of what goes with it) that
 * fits the height of a row and the widest number of the rows. S steps stack the label above the value, I steps put the label
 * on the left and the value (and unit) on the right. One step for all the rows, so the sizes never differ from row to row.
 * ============================================================================================================== */

typedef struct {
    bool    stack;
    uint8_t value;                      /* Bold */
    uint8_t label;                      /* Regular */
    uint8_t unit;                       /* Regular */
    uint8_t text;                       /* Bold: a text, ON/OFF */
    uint8_t error;                      /* Bold from 22 up, Regular under: the first size tried for an error */
    uint8_t gap;                        /* between the value and the unit */
} step_t;

static const step_t k_steps[] = {
    { true,  128, 32, 64, 64, 32, 12 },     /* S128 */
    { true,   96, 28, 48, 48, 28, 10 },     /* S96  */
    { true,   64, 24, 32, 32, 28,  8 },     /* S64  */
    { true,   48, 18, 24, 32, 24,  6 },     /* S48  */
    { false,  48, 22, 24, 32, 24,  6 },     /* I48  */
    { false,  32, 18, 18, 24, 22,  6 },     /* I32  */
    { false,  24, 16, 16, 22, 16,  4 },     /* I24  */
};
#define STEP_COUNT  ((int)(sizeof(k_steps) / sizeof(k_steps[0])))

/* The errors go down from the size of the step through these, until they fit. */
static const uint8_t k_error_px[] = { 32, 28, 24, 22, 18, 16 };

static const lv_font_t *font_regular(uint8_t px)
{
    switch (px)
    {
        case 16: return &roboto_reg_16;
        case 18: return &roboto_reg_18;
        case 24: return &roboto_reg_24;
        case 28: return &roboto_reg_28;
        case 32: return &roboto_reg_32;
        case 48: return &roboto_reg_48;
        case 64: return &roboto_reg_64;
        default: return &roboto_reg_22;
    }
}

static const lv_font_t *font_bold(uint8_t px)
{
    switch (px)
    {
        case 24: return &roboto_bold_24;
        case 28: return &roboto_bold_28;
        case 32: return &roboto_bold_32;
        case 48: return &roboto_bold_48;
        case 64: return &roboto_bold_64;
        case 96: return &roboto_bold_96;
        case 128: return &roboto_bold_128;
        default: return &roboto_bold_22;
    }
}

/* The font of an error of this size: Bold from 22 up, Regular under. */
static const lv_font_t *font_error(uint8_t px)
{
    return px >= 22 ? font_bold(px) : font_regular(px);
}

/* The font of the cross of an error: the symbol font of the same size (it has U+F0156 in each). */
static const lv_font_t *font_cross(uint8_t px)
{
    switch (px)
    {
        case 16: return &symbol_nerdfont_16;
        case 18: return &symbol_nerdfont_18;
        case 24: return &symbol_nerdfont_24;
        case 28: return &symbol_nerdfont_28;
        case 32: return &symbol_nerdfont_32;
        default: return &symbol_nerdfont_22;
    }
}

#define GLYPH_CROSS "\xF3\xB0\x85\x96"      /* U+F0156 */
#define GLYPH_INFO  "\xF3\xB0\x8B\xBD"      /* U+F02FD */
#define GLYPH_WIFI  "\xF3\xB0\x96\xAA"      /* U+F05AA */
#define GLYPH_DASH  "\xE2\x80\x94"          /* U+2014 */

static int text_width(const lv_font_t *font, const char *txt)
{
    lv_point_t size;
    lv_text_get_size(&size, txt, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x;
}

/* The code point at the start of a UTF-8 text (0 for an empty or malformed one). */
static uint32_t utf8_cp(const char *s)
{
    const unsigned char *u = (const unsigned char *)s;
    if (u[0] < 0x80)
        return u[0];
    int more = u[0] >= 0xF0 ? 3 : (u[0] >= 0xE0 ? 2 : (u[0] >= 0xC0 ? 1 : -1));
    if (more < 0)
        return 0;
    uint32_t cp = u[0] & (0x3F >> more);
    for (int i = 1; i <= more; i++)
    {
        if ((u[i] & 0xC0) != 0x80)
            return 0;
        cp = (cp << 6) | (u[i] & 0x3F);
    }
    return cp;
}

static uint32_t first_cp(const char *s)
{
    return utf8_cp(s);
}

static uint32_t last_cp(const char *s)
{
    size_t n = strlen(s);
    if (n == 0)
        return 0;
    size_t i = n - 1;
    while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80)
        i--;
    return utf8_cp(s + i);
}

/* Ink of a glyph, in pixels: the box of the bitmap and where it sits. Zero when the font has no such glyph. */
static bool glyph_of(const lv_font_t *font, uint32_t cp, lv_font_glyph_dsc_t *d)
{
    return cp != 0 && lv_font_get_glyph_dsc(font, d, cp, 0);
}

/* The height of the ink of a digit and of a capital, and what the font keeps under the baseline. */
static int digit_h(const lv_font_t *f)
{
    lv_font_glyph_dsc_t d;
    return glyph_of(f, '0', &d) ? (int)d.box_h : f->line_height * 7 / 10;
}

static int cap_h(const lv_font_t *f)
{
    lv_font_glyph_dsc_t d;
    return glyph_of(f, 'H', &d) ? (int)d.box_h : f->line_height * 7 / 10;
}

/* The distance from the left edge of a label to the ink of its first letter, and from the end of its text to the ink of its
 * last one: the design places the ink at 8 px from the sides of the box, not the label. */
static int left_bearing(const lv_font_t *f, const char *txt)
{
    lv_font_glyph_dsc_t d;
    return glyph_of(f, first_cp(txt), &d) ? (int)d.ofs_x : 0;
}

static int right_bearing(const lv_font_t *f, const char *txt)
{
    lv_font_glyph_dsc_t d;
    if (!glyph_of(f, last_cp(txt), &d))
        return 0;
    const int r = (int)d.adv_w - (int)d.ofs_x - (int)d.box_w;
    return r > 0 ? r : 0;
}

/* The width of a text as the sum of the advances of its letters, without the kerning LVGL applies: the design measures the
 * words of an error that way, and puts the cross that far from the end of the words. */
static int text_width_plain(const lv_font_t *f, const char *txt)
{
    int sum = 0;
    for (const unsigned char *u = (const unsigned char *)txt; *u != '\0';)
    {
        lv_font_glyph_dsc_t d;
        if (glyph_of(f, utf8_cp((const char *)u), &d))
            sum += (int)d.adv_w;
        u += *u < 0x80 ? 1 : (*u >= 0xF0 ? 4 : (*u >= 0xE0 ? 3 : 2));
    }
    return sum;
}

/* The y of a label's box so that its baseline is at `baseline`. */
static int box_y(const lv_font_t *f, int baseline)
{
    return baseline - (f->line_height - f->base_line);
}

/* One pass over the rows: the step of the rule of the page. `rows` rows in a w x h box. */
static int choose_step(const json_value_t *c, int w, int h)
{
    const int n = c->rows > 0 ? c->rows : 1;
    const int wc = w - 2 * JV_PAD;
    const int hc = h - 2 * JV_PAD;
    const int rh = (hc - (n - 1) * JV_RULE) / n;
    for (int i = 0; i < STEP_COUNT; i++)
    {
        const step_t *st = &k_steps[i];
        const lv_font_t *vf = font_bold(st->value);
        const lv_font_t *lf = font_regular(st->label);
        const lv_font_t *uf = font_regular(st->unit);
        const int need_h = st->stack ? cap_h(lf) + lf->base_line + 3 + digit_h(vf) + 16 : digit_h(vf) + 12;
        if (need_h > rh)
            continue;
        const int limit = st->stack ? wc : wc / 2;
        bool fits = true;
        for (int k = 0; k < c->rows && fits; k++)
        {
            const json_value_row_t *r = &c->row[k];
            if (r->kind != JV_KIND_NUMBER)
                continue;
            const int need = text_width(vf, r->text) + (r->unit[0] != '\0' ? st->gap + text_width(uf, r->unit) : 0);
            fits = need <= limit;
        }
        if (fits)
            return i;
    }
    return STEP_COUNT - 1;
}

int widget_json_value_view_step(const json_value_t *c, uint16_t w, uint16_t h)
{
    return choose_step(c, w, h);
}

static lv_obj_t *plain_box(lv_obj_t *parent, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(o, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(o, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(o, 0, LV_PART_MAIN);
    return o;
}

/* A label on one line, `width` px wide at most (the text is cut with dots if it does not fit), its box at x, y. */
static lv_obj_t *label_at(lv_obj_t *parent, const char *text, const lv_font_t *font, int x, int y, int width)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, LV_PART_MAIN);
    lv_obj_set_style_text_color(l, lv_color_black(), LV_PART_MAIN);
    if (width > 0)
    {
        /* LVGL only dots a text that does not fit the height of its label, so the height is the one of a line */
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_width(l, width);
        lv_obj_set_height(l, lv_font_get_line_height(font));
    }
    lv_obj_set_pos(l, x, y);
    return l;
}

static void fill_box(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = plain_box(parent, w, h);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(o, lv_color_black(), LV_PART_MAIN);
    lv_obj_set_pos(o, x, y);
}

/* Where a block of `bw` px goes: at the left margin (stack) or its right ink edge on the right margin (in line). */
typedef struct {
    int w;                              /* of the box */
    int wc;                             /* of the area: w - 16 */
    const step_t *st;
    int baseline;                       /* of the numbers of this row: the bottom of the digits */
    int digit;                          /* height of a digit of the value font */
} ctx_t;

/* the widest a value may be: the whole width stacked, 70 % of it in line (a number: 50 %, it was checked by the step) */
static int value_room(const ctx_t *c)
{
    return c->st->stack ? c->wc : c->wc * 70 / 100;
}

/* returns the width taken by the block (for the label to take the rest) */
static int draw_number(lv_obj_t *p, const ctx_t *c, const json_value_row_t *r)
{
    const step_t *st = c->st;
    const lv_font_t *vf = font_bold(st->value);
    const lv_font_t *uf = font_regular(st->unit);
    const bool unit = r->unit[0] != '\0';
    const int vw = text_width(vf, r->text);
    const int uw = unit ? text_width(uf, r->unit) : 0;
    int vx, ux = 0;
    if (st->stack)
    {
        vx = JV_PAD - left_bearing(vf, r->text);
        ux = vx + vw + st->gap;
    }
    else if (unit)
    {
        ux = c->w - JV_PAD + right_bearing(uf, r->unit) - uw;
        vx = ux - st->gap - vw;
    }
    else
        vx = c->w - JV_PAD + right_bearing(vf, r->text) - vw;
    label_at(p, r->text, vf, vx, box_y(vf, c->baseline), 0);
    if (unit)
        label_at(p, r->unit, uf, ux, box_y(uf, c->baseline), 0);
    return vw + (unit ? st->gap + uw : 0);
}

static int draw_text(lv_obj_t *p, const ctx_t *c, const char *text)
{
    const lv_font_t *tf = font_bold(c->st->text);
    int room = value_room(c);
    const int tw = text_width(tf, text);
    const int bw = tw < room ? tw : room;
    lv_obj_t *l = label_at(p, text, tf, 0, box_y(tf, c->baseline), bw + 2);     /* +2: a text that fits is not dotted for a rounding */
    /* the ink of the last letter (of the dots when the text is cut) ends at the margin */
    const int rsb = right_bearing(tf, tw > room ? "." : text);
    int x = c->st->stack ? JV_PAD - left_bearing(tf, text) : c->w - JV_PAD + rsb - (bw + 2);
    lv_obj_set_x(l, x);
    if (!c->st->stack)
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    return bw;
}

/* ON: white on black. OFF: black in a frame of 2 px. No radius. The pill is the ink of the capitals and a margin that grows
 * with the size of the text (design: 7 and 14 px at 48, 6 and 12 at 32, 4 and 10 under). */
static int draw_pill(lv_obj_t *p, const ctx_t *c, const char *text, bool on)
{
    const lv_font_t *tf = font_bold(c->st->text);
    const int pad_y = c->st->text >= 48 ? 7 : (c->st->text >= 32 ? 6 : 4);
    const int pad_x = c->st->text >= 48 ? 14 : (c->st->text >= 32 ? 12 : 10);
    const int lsb = left_bearing(tf, text);
    const int ink = text_width(tf, text) - lsb - right_bearing(tf, text);
    const int ph = cap_h(tf) + 2 * pad_y;
    const int pw = ink + 2 * pad_x;
    const int px = c->st->stack ? JV_PAD : c->w - JV_PAD - pw;
    const int centre = c->baseline - c->digit / 2;
    const int py = centre - ph / 2;

    lv_obj_t *pill = plain_box(p, pw, ph);
    lv_obj_set_pos(pill, px, py);
    if (on)
    {
        lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_bg_color(pill, lv_color_black(), LV_PART_MAIN);
    }
    else
    {
        lv_obj_set_style_border_width(pill, 2, LV_PART_MAIN);
        lv_obj_set_style_border_color(pill, lv_color_black(), LV_PART_MAIN);
        lv_obj_set_style_border_opa(pill, LV_OPA_COVER, LV_PART_MAIN);
    }
    /* the capitals centred in the pill: the baseline is half a capital under the centre */
    lv_obj_t *l = label_at(p, text, tf, px + pad_x - lsb, box_y(tf, centre + cap_h(tf) / 2), 0);
    lv_obj_set_style_text_color(l, on ? lv_color_white() : lv_color_black(), LV_PART_MAIN);
    return pw;
}

/* A cross and the words of an error, down from the size of the step until they fit the room. */
static int draw_error(lv_obj_t *p, const ctx_t *c, const char *text)
{
    const int room = value_room(c);
    size_t i = 0;
    while (i < sizeof(k_error_px) && k_error_px[i] > c->st->error)
        i++;
    if (i >= sizeof(k_error_px))
        i = sizeof(k_error_px) - 1;
    uint8_t px = k_error_px[i];
    /* what the error would take at the size of the step: the label leaves it that much (the words may then shrink) */
    int nominal = text_width(font_cross(px), GLYPH_CROSS) + px / 4 + text_width(font_error(px), text);
    if (nominal > room)
        nominal = room;
    int cross_gap, total;
    for (;;)
    {
        cross_gap = px / 4;
        total = text_width(font_cross(px), GLYPH_CROSS) + cross_gap + text_width(font_error(px), text);
        if (total <= room || i + 1 >= sizeof(k_error_px))
            break;
        px = k_error_px[++i];
    }
    const lv_font_t *ef = font_error(px);
    const lv_font_t *xf = font_cross(px);
    const int xw = text_width(xf, GLYPH_CROSS);
    int tw = text_width(ef, text);
    const int plain = text_width_plain(ef, text);
    if (xw + cross_gap + plain > room)
        tw = room - xw - cross_gap > 8 ? room - xw - cross_gap : 8;
    const int rsb = right_bearing(ef, text);
    const int block = xw + cross_gap + (plain > tw ? plain : tw);
    const int x0 = c->st->stack ? JV_PAD : c->w - JV_PAD - block;      /* the cross: as if the words ended at the margin */
    const int tx = c->st->stack ? x0 + block - tw : c->w - JV_PAD + rsb - tw;     /* the ink of the words ends at the margin */

    /* the cross: its ink centred on the middle of the capitals of the words */
    lv_font_glyph_dsc_t d;
    int ink_top = 0, ink_h = xf->line_height / 2, ink_dx = 0;
    if (glyph_of(xf, 0xF0156, &d))
    {
        ink_h = (int)d.box_h;
        ink_top = xf->line_height - xf->base_line - (int)d.box_h - (int)d.ofs_y;
        ink_dx = (int)d.ofs_x;
    }
    const int mid = c->baseline - cap_h(ef) / 2;
    label_at(p, GLYPH_CROSS, xf, x0 - ink_dx, mid - ink_top - ink_h / 2, 0);
    label_at(p, text, ef, tx, box_y(ef, c->baseline), tw + 2);
    return nominal;
}

static void view_row(lv_obj_t *p, int y0, int rh, const ctx_t *base, const json_value_row_t *row)
{
    const step_t *st = base->st;
    json_value_row_t as_text;
    const json_value_row_t *r = row;
    if (row->kind == JV_KIND_NUMBER)
    {
        /* a number that does not fit even the smallest step is a text: cut with dots, and its unit is not shown */
        const int need = text_width(font_bold(st->value), row->text) +
                (row->unit[0] != '\0' ? st->gap + text_width(font_regular(st->unit), row->unit) : 0);
        if (need > (st->stack ? base->wc : base->wc / 2))
        {
            as_text = *row;
            as_text.kind = JV_KIND_TEXT;
            as_text.unit[0] = '\0';
            r = &as_text;
        }
    }
    const lv_font_t *vf = font_bold(st->value);
    const lv_font_t *lf = font_regular(st->label);
    const bool has_label = r->label[0] != '\0';
    ctx_t c = *base;
    c.digit = digit_h(vf);

    if (st->stack)
    {
        /* the label above, the value under it, the pair centred in the row by its ink */
        const int cap = has_label ? cap_h(lf) : 0;
        const int block = (has_label ? cap + lf->base_line + 3 : 0) + c.digit;
        const int top = y0 + (rh - block) / 2;
        c.baseline = top + block;
        if (has_label)
            label_at(p, r->label, lf, JV_PAD - left_bearing(lf, r->label), box_y(lf, top + cap), c.wc);
    }
    else
        c.baseline = y0 + (rh - c.digit) / 2 + c.digit;

    int bw = 0;                         /* what the value takes: the label has the rest */
    switch (r->kind)
    {
        case JV_KIND_NUMBER:  bw = draw_number(p, &c, r); break;
        case JV_KIND_TEXT:    bw = draw_text(p, &c, r->text); break;
        case JV_KIND_BOOL:    bw = draw_pill(p, &c, r->text, strcmp(r->text, "ON") == 0); break;
        case JV_KIND_ERROR:   bw = draw_error(p, &c, r->text); break;
        case JV_KIND_ABSENT:
        case JV_KIND_PENDING:
        default:
        {
            const char *mark = r->kind == JV_KIND_ABSENT ? GLYPH_DASH : "...";
            const json_value_row_t dash = { .kind = JV_KIND_NUMBER };
            json_value_row_t tmp = dash;
            snprintf(tmp.text, sizeof(tmp.text), "%s", mark);
            bw = draw_number(p, &c, &tmp);
            break;
        }
    }

    if (!st->stack && has_label)
    {
        /* in line: the label on the left, with what the value leaves, and cut with dots when it is longer */
        int room = c.wc - bw - 12;
        if (room < 8)
            room = 8;
        const int lw = text_width(lf, r->label);
        const int w = lw < room ? lw + 2 : room;
        label_at(p, r->label, lf, JV_PAD - left_bearing(lf, r->label), box_y(lf, c.baseline), w);
    }
}

/* The message of the whole widget: an icon, a title and a hint, at the top left (as the http_button's). */
static void view_notice(lv_obj_t *p, int w, int h, const char *title)
{
    jv_icon_t icon;
    const char *hint = jv_notice_hint(title, &icon);
    const bool small = (w < 300 || h < 160);
    const lv_font_t *ifont = small ? &symbol_nerdfont_28 : &symbol_nerdfont_48;
    const lv_font_t *tfont = small ? &roboto_bold_22 : &roboto_bold_28;
    const lv_font_t *hfont = small ? &roboto_reg_18 : &roboto_reg_22;
    const int icon_px = small ? 32 : 48;
    const int x = small ? 15 : 16;
    const int y = small ? 18 : h / 5;       /* the design: 60 px down in 300 */
    const int gap = small ? 7 : 15;
    const int avail = w > 2 * x ? w - 2 * x : w;
    const char *glyph = icon == JV_ICON_INFO ? GLYPH_INFO : (icon == JV_ICON_WIFI_OFF ? GLYPH_WIFI : GLYPH_CROSS);

    /* The design puts the ink of the first letter where the ink of the reference letter is (an "N" for the title, an "A" for
     * the hint, the info icon for the icon), the title after the ink of its icon, and the cross one pixel higher than the other
     * two icons: the offsets below are what makes the drawing the design's to the pixel. */
    lv_font_glyph_dsc_t d, info;
    int icon_dx = 0, icon_dy = 0, title_dx = 0, hint_dx = 0;
    if (glyph_of(ifont, 0xF02FD, &info) && glyph_of(ifont, first_cp(glyph), &d))
    {
        icon_dx = (int)info.ofs_x - (int)d.ofs_x;
        title_dx = (int)d.box_w - (int)info.box_w;
        icon_dy = icon == JV_ICON_CLOSE ? -1 : 0;
    }
    title_dx += left_bearing(tfont, "N") - left_bearing(tfont, title);
    hint_dx = left_bearing(hfont, "A") - left_bearing(hfont, hint);
    label_at(p, glyph, ifont, 16 + icon_dx, y + icon_dy, 0);
    const int title_x = x + icon_px + gap + title_dx;
    const int tw = w - title_x - JV_PAD > 8 ? w - title_x - JV_PAD : 8;       /* up to the margin: "Response too large" fits at 256 px */
    label_at(p, title, tfont, title_x, y + (small ? 1 : 6), tw);
    lv_obj_t *l = label_at(p, hint, hfont, (small ? 16 : x) + hint_dx, y + icon_px + (small ? 8 : 11), 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, avail);
}

static void view_render(widget_t *widget, json_value_t *c)
{
    if (c->content == NULL)
        return;
    lv_obj_clean(c->content);

    const int w = (int)widget->width;
    const int h = (int)widget->height;
    if (w < 2 * JV_PAD + 1 || h < 2 * JV_PAD + 1)
        return;
    lv_obj_set_size(c->content, w, h);
    lv_obj_set_pos(c->content, 0, 0);

    /* every row has the same error (a single row too), or there is no row: one message for the whole widget */
    const char *title = NULL;
    if (c->rows == 0)
        title = c->notice;
    else
    {
        bool same = true;
        for (int i = 0; i < c->rows; i++)
            if (c->row[i].kind != JV_KIND_ERROR || strcmp(c->row[i].text, c->row[0].text) != 0)
                same = false;
        if (same)
            title = c->row[0].text;
    }
    if (title != NULL)
    {
        view_notice(c->content, w, h, title);
        return;
    }

    const int n = c->rows;
    const int hc = h - 2 * JV_PAD;
    const int rh = (hc - (n - 1) * JV_RULE) / n;
    ctx_t base = { .w = w, .wc = w - 2 * JV_PAD, .st = &k_steps[choose_step(c, w, h)] };
    for (int i = 0; i < n; i++)
    {
        const int y0 = JV_PAD + i * (rh + JV_RULE);
        view_row(c->content, y0, rh, &base, &c->row[i]);
        if (i < n - 1)
            fill_box(c->content, JV_PAD, y0 + rh, base.wc, JV_RULE);
    }
}

/* ================================================================================================================
 * DATA
 * ============================================================================================================== */

static const char *config_get(void *ctx, const char *key)
{
    return widget_config_list_get_value((widget_config_t *)ctx, key);
}

/* A plan in the external RAM (it is about 4 KB and holds secrets: wiped before it is freed). */
static jv_plan_t *plan_new(void)
{
    jv_plan_t *p = heap_caps_calloc(1, sizeof(*p), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p != NULL ? p : calloc(1, sizeof(*p));
}

static void plan_free(jv_plan_t *p)
{
    if (p == NULL)
        return;
    jv_plan_wipe(p);
    free(p);
}

static void row_set_state(json_value_row_t *r, jv_state_t st, int http)
{
    char buf[JV_TEXT_MAX];
    snprintf(r->text, sizeof(r->text), "%s", jv_state_text(st, http, buf, sizeof(buf)));
    r->kind = st == JV_NO_DATA || st == JV_OK ? JV_KIND_PENDING : JV_KIND_ERROR;
}

/* Fills the child from the plan: the labels and units, and `...` where nothing was read (never an old value). */
static void child_from_plan(json_value_t *c, const jv_plan_t *plan)
{
    c->rows = 0;
    c->notice[0] = '\0';
    if (jv_plan_no_address(plan))
    {
        snprintf(c->notice, sizeof(c->notice), "%s", jv_state_text(JV_NO_ADDRESS, 0, NULL, 0));
        return;
    }
    for (int k = 0; k < JV_LINES; k++)
    {
        if (!plan->line[k].active)
            continue;
        json_value_row_t *r = &c->row[c->rows++];
        memset(r, 0, sizeof(*r));
        snprintf(r->label, sizeof(r->label), "%s", plan->line[k].label);
        snprintf(r->unit, sizeof(r->unit), "%s", plan->line[k].unit);
        row_set_state(r, plan->line[k].state == JV_OK ? JV_NO_DATA : plan->line[k].state, 0);
    }
}

esp_err_t widget_json_value_draw(lv_obj_t *screen)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_JSON_VALUE, &widget) != ESP_OK)
        return ESP_FAIL;

    memset(&s_child, 0, sizeof(s_child));
    widget->lv_obj = lv_obj_create(screen);
    widget->child = &s_child;

    lv_obj_set_pos(widget->lv_obj, widget->pos_x, widget->pos_y);
    lv_obj_set_size(widget->lv_obj, widget->width, widget->height);
    lv_obj_remove_flag(widget->lv_obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(widget->lv_obj, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(widget->lv_obj, 0, LV_PART_MAIN);     /* no border of the theme: the padding is the content area */
    lv_obj_set_style_radius(widget->lv_obj, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(widget->lv_obj, 0, LV_PART_MAIN);          /* the rows are placed from the corner of the box */
    widget_frame_apply(widget->lv_obj, widget->width, widget->height);  /* bottom and right frame, inside the box */

    s_child.content = plain_box(widget->lv_obj, 1, 1);

    /* What the settings already say: the labels with `...`, or "No address" at once. Never "Loading...". */
    jv_plan_t *plan = plan_new();
    if (plan != NULL)
    {
        jv_plan_build(plan, config_get, widget->config);
        child_from_plan(&s_child, plan);
        plan_free(plan);
    }
    else
        snprintf(s_child.notice, sizeof(s_child.notice), "%s", jv_state_text(JV_NO_MEMORY, 0, NULL, 0));
    view_render(widget, &s_child);
    return ESP_OK;
}

esp_err_t widget_json_value_erase(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_JSON_VALUE, &widget) != ESP_OK)
        return ESP_FAIL;

    if (widget->lv_obj != NULL)
        lv_obj_delete(widget->lv_obj);
    widget->lv_obj = NULL;
    widget->child = NULL;
    s_child.content = NULL;
    return ESP_OK;
}

esp_err_t widget_json_value_update(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_JSON_VALUE, &widget) != ESP_OK)
        return ESP_FAIL;
    if (widget->lv_obj == NULL)
        return ESP_OK;                  /* never drawn: nothing to move */

    lv_obj_set_size(widget->lv_obj, widget->width, widget->height);
    lv_obj_set_pos(widget->lv_obj, widget->pos_x, widget->pos_y);
    widget_frame_apply(widget->lv_obj, widget->width, widget->height);   /* the size may have crossed the limit */
    view_render(widget, &s_child);      /* the same rows, laid out for the new size */
    return ESP_OK;
}

static jv_fetch_t fetch_kind(esp_err_t err)
{
    switch (err)
    {
        case ESP_OK:                return JV_FETCH_DONE;
        case ESP_ERR_INVALID_SIZE:  return JV_FETCH_TOO_BIG;
        case ESP_ERR_NO_MEM:        return JV_FETCH_NO_MEMORY;
        case ESP_ERR_INVALID_ARG:   return JV_FETCH_BAD_ARGS;
        default:                    return JV_FETCH_FAILED;
    }
}

static bool station_connected(void)
{
    return s_wifi_event_group != NULL && (xEventGroupGetBits(s_wifi_event_group) & WIFI_STA_CONNECTED_BIT) != 0;
}

/* The memory a cJSON tree will use: the PSRAM (a node goes to the internal RAM first, and to the PSRAM when that is full). */
static size_t free_psram(void)
{
    return heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
}

static void log_memory(const char *when)
{
    ESP_LOGI(TAG, "%s: free internal %u (lowest ever %u), free external %u, task stack never below %u bytes free", when,
            (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
            (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)uxTaskGetStackHighWaterMark(NULL));
}

/* A state that another try can change (the network, the server, the memory), as opposed to one that the settings or the
 * document cause (a path, an address, a 401): only the first kind asks the update manager to try again. */
static bool state_is_transient(jv_state_t s, int http)
{
    return s == JV_NO_NETWORK || s == JV_NO_ANSWER || s == JV_NO_MEMORY || (s == JV_HTTP && http >= 500);
}

esp_err_t widget_json_value_update_data(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_JSON_VALUE, &widget) != ESP_OK)
        return ESP_FAIL;
    if (widget->lv_obj == NULL || widget->child != &s_child)
        return ESP_FAIL;

    jv_plan_t *plan = plan_new();
    if (plan == NULL)
    {
        ESP_LOGW(TAG, "no memory for the plan");
        return ESP_FAIL;
    }
    jv_plan_build(plan, config_get, widget->config);
    if (plan->decimals_bad)
        ESP_LOGW(TAG, "a decimals setting is not a number from 0 to %d: its numbers are shown as the server sends them", JV_DECIMALS_MAX);
    if (plan->auth_bad)
        ESP_LOGW(TAG, "the authorization setting is too long or has a control character: nothing is requested");

    const bool link = station_connected();
    if (link && !jv_plan_no_address(plan) && heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < JV_TLS_INTERNAL_MIN)
    {
        for (int u = 0; u < plan->url_count; u++)
            if (strncmp(plan->url[u], "https://", 8) == 0)
            {
                /* A TLS session takes about 45 KB of internal RAM at its peak: while the HTTP server is up the board may not
                 * have it. What is on the screen stays, and the update manager runs this update again later. */
                ESP_LOGW(TAG, "not enough internal memory for a TLS session now (%u bytes free, %u needed): update postponed",
                        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)JV_TLS_INTERNAL_MIN);
                plan_free(plan);
                return ESP_FAIL;
            }
    }

    child_from_plan(&s_child, plan);
    if (jv_plan_no_address(plan))
    {
        view_render(widget, &s_child);
        plan_free(plan);
        ESP_LOGI(TAG, "no address set");
        return ESP_OK;
    }

    /* the state of each row; rows are the active lines in order */
    jv_state_t state[JV_LINES];
    int http[JV_LINES];
    int row_of[JV_LINES];
    int rows = 0;
    for (int k = 0; k < JV_LINES; k++)
    {
        row_of[k] = plan->line[k].active ? rows++ : -1;
        state[k] = plan->line[k].state;
        http[k] = 0;
    }

    int requests = 0;
    const int64_t t_start = esp_timer_get_time();
    log_memory("before the update");

    for (int u = 0; u < plan->url_count; u++)
    {
        bool wanted = false;
        for (int k = 0; k < JV_LINES; k++)
            if (plan->line[k].active && plan->line[k].url_index == u && state[k] == JV_OK)
                wanted = true;
        if (!wanted)
            continue;                   /* every line of this address has a problem of its own (its path): nothing to ask */

        jv_state_t addr_state = JV_OK;
        int addr_http = 0;
        char *body = NULL;
        int len = 0;
        if (!link)
            addr_state = JV_NO_NETWORK;
        else
        {
            http_header_t headers[2] = { { "Accept", "application/json" }, { NULL, NULL } };
            size_t header_count = 1;
            if (plan->authorization[0] != '\0')
                headers[header_count++] = (http_header_t){ "Authorization", plan->authorization };
            int status = -1;
            requests++;
            const esp_err_t err = https_request_limited(plan->url[u], HTTP_METHOD_GET, headers, header_count, NULL, 0, JV_BODY_MAX,
                    &body, &status, &len);
            addr_state = jv_state_from_fetch(fetch_kind(err), status, link);
            addr_http = status;
            if (err != ESP_OK)
                ESP_LOGW(TAG, "request %d failed: %s (http status %d)", u + 1, esp_err_to_name(err), status);
            else if (addr_state != JV_OK)
                ESP_LOGW(TAG, "request %d: the server answered http status %d", u + 1, status);
            else
                ESP_LOGI(TAG, "request %d: %d bytes", u + 1, len);
        }

        /* the answer is read once for all the lines of this address: a tree (cJSON), then a walk by each path */
        jp_doc_t *doc = NULL;
        jv_state_t doc_state = JV_OK;
        if (addr_state == JV_OK)
        {
            doc_state = jv_state_from_extract(jp_parse(body, (size_t)len, free_psram, &doc));
            if (doc_state != JV_OK)
                ESP_LOGW(TAG, "request %d: the answer cannot be read (state %d, %d bytes, free PSRAM %u)", u + 1, (int)doc_state, len,
                        (unsigned)free_psram());
        }
        for (int k = 0; k < JV_LINES; k++)
        {
            if (!plan->line[k].active || plan->line[k].url_index != u || state[k] != JV_OK)
                continue;
            json_value_row_t *r = &s_child.row[row_of[k]];
            if (addr_state == JV_OK && doc_state != JV_OK)
            {
                state[k] = doc_state;
                continue;
            }
            if (addr_state != JV_OK)
            {
                state[k] = addr_state;
                http[k] = addr_http;
                continue;
            }
            char text[JV_TEXT_MAX];
            jv_kind_t kind = JV_KIND_ERROR;
            state[k] = jv_read(doc, &plan->line[k], text, sizeof(text), &kind);
            if (state[k] == JV_NO_VALUE)        /* null or an empty text: a dash, not a failure */
            {
                state[k] = JV_OK;
                kind = JV_KIND_ABSENT;
                text[0] = '\0';
            }
            if (state[k] == JV_OK)
            {
                snprintf(r->text, sizeof(r->text), "%s", text);
                r->kind = kind;
            }
        }
        jp_free(doc);                   /* the tree and the body, before the drawing: they are the large blocks */
        free(body);
    }

    /* the words of every row that has no value, the result of the cycle */
    int values = 0, transient = 0;
    for (int k = 0; k < JV_LINES; k++)
    {
        if (!plan->line[k].active)
            continue;
        if (state[k] == JV_OK)
            values++;
        else
        {
            row_set_state(&s_child.row[row_of[k]], state[k], http[k]);
            if (state_is_transient(state[k], http[k]))
                transient++;
        }
    }
    plan_free(plan);

    view_render(widget, &s_child);
    ESP_LOGI(TAG, "update done: %d line(s), %d with a value, %d request(s), %lld ms", rows, values, requests,
            (long long)((esp_timer_get_time() - t_start) / 1000));
    for (int k = 0; k < JV_LINES; k++)
        if (row_of[k] >= 0 && state[k] != JV_OK)
            ESP_LOGI(TAG, "line %d: state %d", k + 1, (int)state[k]);
    log_memory("after the update");

    /* A failure that another try can cure, with nothing to show, asks for a new try (the update manager). The words
     * of the other states stay on the screen: a user who set a wrong path has to read it. */
    return (values == 0 && transient > 0) ? ESP_FAIL : ESP_OK;
}
