#include "calendar_week.h"
#include "font.h"
#include "lvgl.h"
#include "time_format.h"
#include <stdlib.h>
#include <string.h>

/* See calendar_week.h. The objects are as few and as light as LVGL allows: a rectangle is an lv_obj with shared static
 * styles (no style of its own), a label is an lv_label with a shared style per font and colour. */

static const lv_font_t *font_of(cal_week_font_t f)
{
    switch (f)
    {
        case CAL_FONT_B14: return &roboto_bold_14;
        case CAL_FONT_B16: return &roboto_bold_16;
        case CAL_FONT_B22: return &roboto_bold_22;
        case CAL_FONT_B28: return &roboto_bold_28;
        case CAL_FONT_R14: return &roboto_reg_14;
        case CAL_FONT_R16: return &roboto_reg_16;
        case CAL_FONT_R22:
        default:           return &roboto_reg_22;
    }
}

/* ---- measuring, with the function LVGL's labels use ---- */

static int measure_lines(void *ctx, cal_week_font_t f, const char *text, int width)
{
    (void)ctx;
    const lv_font_t *font = font_of(f);
    lv_point_t size;
    lv_text_get_size(&size, text, font, 0, 0, width, LV_TEXT_FLAG_NONE);
    const int lh = lv_font_get_line_height(font);
    const int n = lh > 0 ? (size.y + lh - 1) / lh : 1;
    return n < 1 ? 1 : n;
}

/* A title of two lines: the break is made here, at the last space where the first line still fits, and the space is replaced by
 * the line feed. LVGL, when the space itself does not fit, breaks before it and starts the second line with that space (an
 * indent of one space, the design has none). Returns the text to give the label (buf) or the text itself (nothing to break). */
static const char *break_title(const lv_font_t *font, const char *text, int width, char *buf, size_t size)
{
    const size_t n = strlen(text);
    if (n + 1 > size)
        return text;
    lv_point_t sz;
    lv_text_get_size(&sz, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (sz.x <= width)
        return text;                                    /* one line */
    int cut = -1;
    for (size_t i = 1; i < n; i++)
    {
        if (text[i] != ' ')
            continue;
        memcpy(buf, text, i);
        buf[i] = '\0';
        lv_text_get_size(&sz, buf, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (sz.x > width)
            break;
        cut = (int)i;
    }
    if (cut < 0)
        return text;                                    /* the first word is longer than the line: LVGL breaks it */
    memcpy(buf, text, n + 1);
    buf[cut] = '\n';
    return buf;
}

static int measure_ink_right(void *ctx, cal_week_font_t f, const char *text)
{
    (void)ctx;
    const lv_font_t *font = font_of(f);
    int x = 0;                                          /* the advances of the glyphs before the last one */
    int right = 0;
    for (const char *p = text; *p != '\0'; p++)
    {
        lv_font_glyph_dsc_t d;
        if (!lv_font_get_glyph_dsc(font, &d, (uint32_t)(unsigned char)*p, 0))
            continue;
        right = x + d.ofs_x + (int)d.box_w;
        x += (int)d.adv_w;
    }
    return right;
}

/* ---- shared styles ---- */

static lv_style_t s_black;                              /* filled rectangle */
static lv_style_t s_frame;                              /* 2 px frame, transparent inside */
static lv_style_t s_clear;                              /* hatching: a transparent child with the tiled image */
static lv_style_t s_label[CAL_FONT_COUNT][2];           /* [font][white] */
static bool s_styles_ready;

/* Hatching, the pattern of "Calibrating" of the air band: an 8x8 1-bit image tiled, bars of 2 px every 4 px (palette 0
 * transparent, 1 opaque black; each row 0xCC = black, black, clear, clear, black, black, clear, clear). */
static const uint8_t HATCH_MAP[] = {
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0xFF,
    0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC,
};
#define HATCH_TILE      8
#define HATCH_MARGIN    2                               /* clear px between the frame and the first bar */
#define FRAME_W         2

static const lv_image_dsc_t HATCH_IMAGE = {
    .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_I1, .flags = 0, .w = HATCH_TILE, .h = HATCH_TILE, .stride = 1 },
    .data_size = sizeof(HATCH_MAP),
    .data = HATCH_MAP,
};

static void init_styles(void)
{
    if (s_styles_ready)
        return;
    lv_style_init(&s_black);
    lv_style_set_bg_color(&s_black, lv_color_black());
    lv_style_set_bg_opa(&s_black, LV_OPA_COVER);
    lv_style_set_border_width(&s_black, 0);
    lv_style_set_radius(&s_black, 0);
    lv_style_set_pad_all(&s_black, 0);

    lv_style_init(&s_frame);
    lv_style_set_bg_opa(&s_frame, LV_OPA_TRANSP);
    lv_style_set_border_color(&s_frame, lv_color_black());
    lv_style_set_border_opa(&s_frame, LV_OPA_COVER);
    lv_style_set_border_width(&s_frame, FRAME_W);
    lv_style_set_radius(&s_frame, 0);
    lv_style_set_pad_all(&s_frame, 0);

    lv_style_init(&s_clear);
    lv_style_set_bg_opa(&s_clear, LV_OPA_TRANSP);
    lv_style_set_bg_image_src(&s_clear, &HATCH_IMAGE);
    lv_style_set_bg_image_tiled(&s_clear, true);
    lv_style_set_border_width(&s_clear, 0);
    lv_style_set_pad_all(&s_clear, 0);

    for (int f = 0; f < CAL_FONT_COUNT; f++)
        for (int w = 0; w < 2; w++)
        {
            lv_style_init(&s_label[f][w]);
            lv_style_set_text_font(&s_label[f][w], font_of((cal_week_font_t)f));
            lv_style_set_text_color(&s_label[f][w], w ? lv_color_white() : lv_color_black());
        }
    s_styles_ready = true;
}

/* ---- objects ---- */

static lv_obj_t *new_box(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);                         /* the theme gives a plain box a border, padding and a scrollbar */
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    return o;
}

/* The distance from the origin of a label to the ink of its first glyph. */
static int first_bearing(const lv_font_t *font, const char *text)
{
    lv_font_glyph_dsc_t dsc;
    if (text == NULL || text[0] == '\0' || !lv_font_get_glyph_dsc(font, &dsc, (uint32_t)(unsigned char)text[0], 0))
        return 0;
    return dsc.ofs_x;
}

static int draw_element(lv_obj_t *parent, const cal_week_el_t *e)
{
    switch ((cal_el_kind_t)e->kind)
    {
        case CAL_EL_RECT:
        {
            lv_obj_t *o = new_box(parent, e->x, e->y, e->w, e->h);
            lv_obj_add_style(o, &s_black, LV_PART_MAIN);
            return 1;
        }
        case CAL_EL_FRAME:
        {
            lv_obj_t *o = new_box(parent, e->x, e->y, e->w, e->h);
            lv_obj_add_style(o, &s_frame, LV_PART_MAIN);
            return 1;
        }
        case CAL_EL_HATCH:
        {
            /* frame, then inside it HATCH_MARGIN clear px and a 2 px bar every 4 px, the last ending HATCH_MARGIN before the frame */
            lv_obj_t *o = new_box(parent, e->x, e->y, e->w, e->h);
            lv_obj_add_style(o, &s_frame, LV_PART_MAIN);
            lv_obj_t *h = new_box(o, HATCH_MARGIN, 0, 1, 1);
            lv_obj_add_style(h, &s_clear, LV_PART_MAIN);
            const int avail = e->w - 2 * FRAME_W - 2 * HATCH_MARGIN;
            int bars = (avail + 2) / 4;
            if (bars < 1)
                bars = 1;
            lv_obj_set_size(h, 4 * (bars - 1) + 2, e->h - 2 * FRAME_W);
            return 2;
        }
        case CAL_EL_LABEL:
        default:
        {
            lv_obj_t *l = lv_label_create(parent);
            lv_obj_remove_style_all(l);
            lv_obj_add_style(l, &s_label[e->font][e->white ? 1 : 0], LV_PART_MAIN);
            lv_label_set_long_mode(l, e->lines >= 1 && e->text != NULL ? LV_LABEL_LONG_DOT : LV_LABEL_LONG_CLIP);
            const char *text = calendar_week_el_text(e);
            char wrapped[96];
            if (e->lines >= 2 && e->text != NULL)
                text = break_title(font_of(e->font), text, e->w, wrapped, sizeof(wrapped));
            lv_label_set_text(l, text);
            lv_obj_set_pos(l, e->x, e->y);
            lv_obj_set_size(l, e->w, e->h);
            return 1;
        }
    }
}

void calendar_week_draw(lv_obj_t *content, int box_w, int box_h, time_t now, int count, cal_week_event_fn get, const void *ctx,
        int in_window, cal_week_draw_stats_t *stats)
{
    init_styles();
    lv_obj_clean(content);

    /* 224 x 40 bytes of elements and the stats of the layout: not on a task stack (a PUT draws on the 4 KB stack of widget_manager_task) */
    struct { cal_week_el_t el[CAL_WEEK_MAX_EL]; cal_week_stats_t ls; } *work = malloc(sizeof(*work));
    if (work == NULL)
    {
        calendar_week_draw_message(content, box_w, "Calendar unavailable");
        if (stats != NULL)
            memset(stats, 0, sizeof(*stats));
        return;
    }
    const cal_week_input_t in = {
        .box_w = box_w, .box_h = box_h, .now = now, .count = count, .get = get, .ctx = ctx, .in_window = in_window,
        .measure = { measure_lines, measure_ink_right, NULL },
        .fmt = time_format_current(),
    };
    cal_week_el_t *el = work->el;
    cal_week_stats_t *lsp = &work->ls;
    const int n = calendar_week_layout(&in, el, CAL_WEEK_MAX_EL, lsp);
    if (n <= 0)
    {
        free(work);                                                   /* the work tables could not be allocated */
        calendar_week_draw_message(content, box_w, "Calendar unavailable");
        if (stats != NULL)
            memset(stats, 0, sizeof(*stats));
        return;
    }

    int objects = 0;
    for (int i = 0; i < n; i++)
        objects += draw_element(content, &el[i]);

    if (lsp->state == CAL_WEEK_EMPTY)
    {
        const cal_view_t view = (box_w >= CAL_WEEK_BOX_L_W && box_h >= CAL_WEEK_BOX_L_H) ? CAL_VIEW_WEEK_L : CAL_VIEW_WEEK_M;
        int x, y;
        calendar_week_message_pos(view, true, &x, &y);
        x -= first_bearing(&roboto_reg_22, "No upcoming events");
        cal_week_el_t msg;
        memset(&msg, 0, sizeof(msg));
        msg.kind = CAL_EL_LABEL;
        msg.font = CAL_FONT_R22;
        msg.lines = 1;
        msg.x = (int16_t)x;
        msg.y = (int16_t)y;
        msg.w = (int16_t)(box_w - x - 16);
        msg.h = 26;
        msg.text = "No upcoming events";
        objects += draw_element(content, &msg);
    }
    if (stats != NULL)
    {
        stats->objects = objects;
        stats->elements = n;
        stats->lines = lsp->lines_total;
        stats->state = lsp->state;
        stats->layout = *lsp;
    }
    free(work);
}

void calendar_week_draw_message(lv_obj_t *content, int box_w, const char *text)
{
    init_styles();
    lv_obj_clean(content);
    int x, y;
    calendar_week_message_pos(CAL_VIEW_WEEK_M, false, &x, &y);
    x -= first_bearing(&roboto_reg_22, text);
    lv_obj_t *l = lv_label_create(content);
    lv_obj_remove_style_all(l);
    lv_obj_add_style(l, &s_label[CAL_FONT_R22][0], LV_PART_MAIN);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_label_set_text(l, text);
    lv_obj_set_pos(l, x, y);
    lv_obj_set_width(l, box_w - 2 * x);                              /* one line; the longest state fits a 480 px box */
    lv_obj_set_height(l, 26);
}
