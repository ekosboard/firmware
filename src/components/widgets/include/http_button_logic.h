#ifndef HTTP_BUTTON_LOGIC_H
#define HTTP_BUTTON_LOGIC_H

/* The decisions of the http_button widget that do not need LVGL or ESP-IDF: grid, size of a cell, what a
 * cell shows, cleaning of the settings. Checked on the host (test_http_button_logic.c). The rules are those
 * of design/SPEC.md section 8.4. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HB_MAX_BUTTONS      4
#define HB_LABEL_MAX        31      /* bytes of a label kept (UTF-8 is cut between two characters) */
#define HB_MARGIN           8       /* between the box and the cells */
#define HB_GAP              8       /* between two cells */
#define HB_MIN_CELL_W       88      /* 17.9 mm on the 7.5" panel: the smallest cell a finger hits */
#define HB_MIN_CELL_H       48

typedef struct {
    uint16_t x, y, w, h;
} hb_rect_t;

typedef struct {
    bool        compact;        /* label only, no icon, in a cell shorter than 96 px */
    uint8_t     icon_px;        /* 0 (compact), 48 or 96 */
    uint8_t     label_px;       /* 22, 28 or 32: the Roboto Bold size of the label */
} hb_cell_style_t;

#ifdef __cplusplus
extern "C" {
#endif

    /**
     * Grid for n buttons (1 to 4) in a box of w x h: the first of the candidates, in the order of the
     * spec, whose cells are all at least 88 x 48. When none fits (a box under the minimum size) the last
     * candidate is returned anyway: the widget never refuses to draw. Returns false when n is not 1 to 4.
     */
    bool hb_grid_choose(uint8_t n, uint16_t w, uint16_t h, uint8_t *cols, uint8_t *rows);

    /** Position and size of cell `index` (0 to n-1, row by row) of a cols x rows grid in a w x h box. The last
     *  column and the last row take what is left. Returns false for a cell outside the grid. */
    bool hb_cell_rect(uint8_t index, uint8_t cols, uint8_t rows, uint16_t w, uint16_t h, hb_rect_t *out);

    /** What a cell of cw x ch shows. */
    hb_cell_style_t hb_cell_style(uint16_t cw, uint16_t ch);

    /** Rows between the bottom of the icon's ink and the top of the label's box, by label size (design, SPEC 8.4). */
    int16_t hb_icon_label_gap(uint8_t label_px);

    /** The code point of the first UTF-8 character of s, 0 for an empty or invalid string. */
    uint32_t hb_first_codepoint(const char *s);

    /** Vertical positions, in the content area of a cell: the top of the icon's box and the top of the label's box. */
    typedef struct {
        int16_t icon_y;
        int16_t label_y;
    } hb_stack_t;

    /**
     * Stacks an icon and a label the way the design does (SPEC 8.4): the ink of the icon (icon_ink_top rows below the
     * top of its box, icon_ink_h rows high), then the label box gap rows under that ink, the pair counted down to the
     * label's baseline (label_ascent = line height - base line) and centred in inner_h.
     */
    hb_stack_t hb_stack_layout(int16_t inner_h, int16_t icon_ink_top, int16_t icon_ink_h, int16_t gap, int16_t label_ascent);

    /** True when every label font has a glyph for the code point (Latin-1 and some punctuation, see the .c file). */
    bool hb_codepoint_supported(uint32_t cp);

    /**
     * Cleans a label: control characters removed, spaces trimmed, at most max bytes (a UTF-8 character is
     * never cut), invalid UTF-8 bytes dropped, a character the fonts lack replaced by '?' (the project's fonts loop
     * for ever on a missing glyph, see hb_codepoint_supported()). An empty result takes the default
     * "Button <number>". out_size must be at least HB_LABEL_MAX + 1.
     */
    void hb_label_clean(const char *in, uint8_t number, char *out, size_t out_size);

    /** UTF-8 glyph of an icon name of the list of the spec ("light", "garage_open", ...), or NULL. */
    const char *hb_icon_glyph(const char *name);

    /** Glyphs of the states. */
    const char *hb_glyph_sync(void);
    const char *hb_glyph_close(void);
    const char *hb_glyph_info(void);

    /** True for an HTTP status code of success (2xx). */
    bool hb_status_is_success(int status);

    /** Least time, in ms, from the press to the end of the "Sending" state. The e-paper needs about 0.3 s to show
     *  a frame, so a request that ends in 30 ms would have its result queued behind the "Sending" frame; the
     *  black cell is kept long enough to be seen and the finger that is still on the glass is not read as a
     *  second press (measured on a board: a second request about 0.65 s after the first). */
    #define HB_SENDING_MIN_MS 2000

    /** How much longer the "Sending" state has to last when the request took elapsed_ms. */
    uint32_t hb_sending_wait_ms(uint32_t elapsed_ms);

#ifdef __cplusplus
}
#endif

#endif
