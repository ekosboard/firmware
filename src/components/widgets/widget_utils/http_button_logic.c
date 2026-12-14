#include "http_button_logic.h"

#include <ctype.h>
#include <string.h>

/* ------------------------------------------------------------------ grid */

static uint16_t cell_dim(uint16_t total, uint8_t count)
{
    int space = (int)total - 2 * HB_MARGIN - (count - 1) * HB_GAP;
    return space > 0 ? (uint16_t)(space / count) : 0;
}

bool hb_grid_choose(uint8_t n, uint16_t w, uint16_t h, uint8_t *cols, uint8_t *rows)
{
    /* Candidates (cols, rows) in the order of the spec; the landscape or portrait order is the only
     * difference between the two tables. */
    static const uint8_t n1[][2] = { {1, 1} };
    static const uint8_t n2_land[][2] = { {2, 1}, {1, 2} };
    static const uint8_t n2_port[][2] = { {1, 2}, {2, 1} };
    static const uint8_t n3_land[][2] = { {3, 1}, {2, 2}, {1, 3} };
    static const uint8_t n3_port[][2] = { {1, 3}, {2, 2}, {3, 1} };
    static const uint8_t n4[][2] = { {2, 2} };

    bool landscape = w >= h;
    const uint8_t (*list)[2];
    size_t count;

    switch (n)
    {
        case 1: list = n1;                        count = 1; break;
        case 2: list = landscape ? n2_land : n2_port; count = 2; break;
        case 3: list = landscape ? n3_land : n3_port; count = 3; break;
        case 4: list = n4;                        count = 1; break;
        default: return false;
    }

    size_t pick = count - 1;
    for (size_t i = 0; i < count; i++)
    {
        if (cell_dim(w, list[i][0]) >= HB_MIN_CELL_W && cell_dim(h, list[i][1]) >= HB_MIN_CELL_H)
        {
            pick = i;
            break;
        }
    }
    if (cols)
        *cols = list[pick][0];
    if (rows)
        *rows = list[pick][1];
    return true;
}

bool hb_cell_rect(uint8_t index, uint8_t cols, uint8_t rows, uint16_t w, uint16_t h, hb_rect_t *out)
{
    if (!out || cols == 0 || rows == 0 || index >= cols * rows)
        return false;

    uint8_t col = index % cols;
    uint8_t row = index / cols;
    uint16_t cw = cell_dim(w, cols);
    uint16_t ch = cell_dim(h, rows);

    out->x = (uint16_t)(HB_MARGIN + col * (cw + HB_GAP));
    out->y = (uint16_t)(HB_MARGIN + row * (ch + HB_GAP));
    /* the last column and the last row take the rest (what the integer division left) */
    out->w = (col == cols - 1) ? (uint16_t)(w > HB_MARGIN + out->x ? w - HB_MARGIN - out->x : 0) : cw;
    out->h = (row == rows - 1) ? (uint16_t)(h > HB_MARGIN + out->y ? h - HB_MARGIN - out->y : 0) : ch;
    return true;
}

hb_cell_style_t hb_cell_style(uint16_t cw, uint16_t ch)
{
    hb_cell_style_t style;

    style.compact = ch < 96;
    style.icon_px = style.compact ? 0 : ((ch >= 160 && cw >= 120) ? 96 : 48);
    style.label_px = cw >= 160 ? (ch >= 160 ? 32 : 28) : 22;
    return style;
}

/* ---------------------------------------------------------------- labels */

/* Length of the UTF-8 character that starts at s (1 to 4), or 0 when the bytes are not valid UTF-8. */
static size_t utf8_char_len(const unsigned char *s, size_t avail)
{
    size_t len;
    if (s[0] < 0x80)
        return 1;
    else if (s[0] >= 0xC2 && s[0] <= 0xDF)
        len = 2;
    else if (s[0] >= 0xE0 && s[0] <= 0xEF)
        len = 3;
    else if (s[0] >= 0xF0 && s[0] <= 0xF4)
        len = 4;
    else
        return 0;

    if (len > avail)
        return 0;
    for (size_t i = 1; i < len; i++)
        if ((s[i] & 0xC0) != 0x80)
            return 0;
    return len;
}

/* The code points that ALL the label fonts (roboto_bold_22, _28 and _32) contain, found by asking LVGL for every code
 * point from U+0020 to U+3000 (host probe, 2026-12-04). It is not a nicety: the project's fonts have themselves as
 * fallback, so lv_font_get_glyph_dsc() loops for ever on a code point they lack and the LVGL task freezes. A label
 * the user typed must therefore never hold anything outside this table. */
typedef struct { uint16_t first; uint16_t last; } hb_range_t;

static const hb_range_t k_label_glyphs[] = {
    { 0x0020, 0x007E }, { 0x00A0, 0x00FF },
    { 0x2010, 0x2011 }, { 0x2013, 0x2015 }, { 0x2017, 0x201E }, { 0x2020, 0x2022 }, { 0x2025, 0x2027 },
    { 0x2030, 0x2030 }, { 0x2032, 0x2033 }, { 0x2039, 0x203A }, { 0x203C, 0x203C }, { 0x2044, 0x2044 },
    { 0x20A3, 0x20A4 }, { 0x20A6, 0x20AC }, { 0x20B1, 0x20B1 }, { 0x20B9, 0x20BA }, { 0x20BC, 0x20BD },
};

bool hb_codepoint_supported(uint32_t cp)
{
    for (size_t i = 0; i < sizeof(k_label_glyphs) / sizeof(k_label_glyphs[0]); i++)
        if (cp >= k_label_glyphs[i].first && cp <= k_label_glyphs[i].last)
            return true;
    return false;
}

/* The code point of a well-formed sequence of len bytes (utf8_char_len() already checked the shape). */
static uint32_t utf8_decode(const unsigned char *s, size_t len)
{
    if (len == 1)
        return s[0];
    uint32_t cp = s[0] & (0xFFu >> (len + 1));
    for (size_t i = 1; i < len; i++)
        cp = (cp << 6) | (s[i] & 0x3Fu);
    return cp;
}

void hb_label_clean(const char *in, uint8_t number, char *out, size_t out_size)
{
    if (!out || out_size == 0)
        return;
    out[0] = '\0';

    size_t max = out_size - 1 < HB_LABEL_MAX ? out_size - 1 : HB_LABEL_MAX;
    size_t used = 0;

    if (in)
    {
        const unsigned char *p = (const unsigned char *)in;
        size_t left = strlen(in);

        while (left > 0 && isspace(*p))     /* leading spaces */
        {
            p++;
            left--;
        }

        while (left > 0)
        {
            size_t len = utf8_char_len(p, left);
            if (len == 0 || (len == 1 && (*p < 0x20 || *p == 0x7f)))
            {
                p++;                        /* invalid byte or control character: dropped */
                left--;
                continue;
            }
            const bool supported = hb_codepoint_supported(utf8_decode(p, len));
            const size_t out_len = supported ? len : 1;     /* a glyph the fonts lack becomes '?' */
            if (used + out_len > max)
                break;
            if (supported)
                memcpy(out + used, p, len);
            else
                out[used] = '?';
            used += out_len;
            p += len;
            left -= len;
        }
        while (used > 0 && out[used - 1] == ' ')   /* trailing spaces */
            used--;
        out[used] = '\0';
    }

    if (used == 0 && number >= 1 && number <= HB_MAX_BUTTONS && out_size >= sizeof("Button 1"))
    {
        memcpy(out, "Button ", 7);
        out[7] = (char)('0' + number);
        out[8] = '\0';
    }
}

/* ----------------------------------------------------------------- icons */

static const struct {
    const char *name;
    const char *glyph;
} s_icons[] = {
    { "light",          "\xF3\xB0\x8C\xAD" },   /* U+F032D */
    { "light_off",      "\xF3\xB0\x8C\xAB" },   /* U+F032B */
    { "power",          "\xF3\xB1\x90\x8B" },   /* U+F140B */
    { "garage_open",    "\xF3\xB1\x8B\x94" },   /* U+F12D4 */
    { "garage_closed",  "\xF3\xB1\x8B\x93" },   /* U+F12D3 */
    { "home",           "\xF3\xB0\x9F\x91" },   /* U+F07D1 */
    { "bell",           "\xF3\xB0\x82\x9A" },   /* U+F009A */
    { "play",           "\xF3\xB0\x90\x8A" },   /* U+F040A */
    { "stop",           "\xF3\xB0\x93\x9B" },   /* U+F04DB */
    { "refresh",        "\xF3\xB0\x91\x90" },   /* U+F0450 */
    { "sleep",          "\xF3\xB0\x92\xB2" },   /* U+F04B2 */
    { "check",          "\xF3\xB0\x84\xAC" },   /* U+F012C */
};

const char *hb_icon_glyph(const char *name)
{
    if (!name)
        return NULL;

    while (isspace((unsigned char)*name))
        name++;
    size_t len = strlen(name);
    while (len > 0 && isspace((unsigned char)name[len - 1]))
        len--;
    if (len == 0)
        return NULL;

    for (size_t i = 0; i < sizeof(s_icons) / sizeof(s_icons[0]); i++)
        if (strlen(s_icons[i].name) == len && strncasecmp(s_icons[i].name, name, len) == 0)
            return s_icons[i].glyph;
    return NULL;
}

const char *hb_glyph_sync(void)  { return "\xF3\xB0\x93\xA6"; }    /* U+F04E6 */
const char *hb_glyph_close(void) { return "\xF3\xB0\x85\x96"; }    /* U+F0156 */
const char *hb_glyph_info(void)  { return "\xF3\xB0\x8B\xBD"; }    /* U+F02FD */

bool hb_status_is_success(int status)
{
    return status >= 200 && status <= 299;
}

uint32_t hb_sending_wait_ms(uint32_t elapsed_ms)
{
    return elapsed_ms >= HB_SENDING_MIN_MS ? 0 : HB_SENDING_MIN_MS - elapsed_ms;
}

uint32_t hb_first_codepoint(const char *s)
{
    if (!s || !s[0])
        return 0;
    const unsigned char *p = (const unsigned char *)s;
    size_t len = utf8_char_len(p, strlen(s));
    return len ? utf8_decode(p, len) : 0;
}

hb_stack_t hb_stack_layout(int16_t inner_h, int16_t icon_ink_top, int16_t icon_ink_h, int16_t gap, int16_t label_ascent)
{
    /* The design stacks the INK of the icon and the label down to its baseline, and centres that in the cell: the
     * label box starts under the icon's ink, so a short icon (a garage) sits lower in its box than a tall one (a
     * lamp) and both labels stay right under their icon. */
    hb_stack_t out;
    int16_t stack = (int16_t)(icon_ink_h + gap + label_ascent);
    int16_t top = (int16_t)((inner_h - stack) / 2);
    if (top < 0)
        top = 0;
    out.icon_y = (int16_t)(top - icon_ink_top);
    out.label_y = (int16_t)(top + icon_ink_h + gap);
    return out;
}

int16_t hb_icon_label_gap(uint8_t label_px)
{
    /* Read from the label boxes of the design: b32 right under the ink, b28 2 rows lower, b22 3 rows lower (the
     * capital letters of a smaller font start lower in their box, so the white between icon and letters is the same). */
    if (label_px >= 32)
        return 0;
    return label_px >= 28 ? 2 : 3;
}
