/* Helpers to build a screen from absolute positions (see draw_common.h). Used by the
 * system screens of draw/screen/system/. Not thread safe: the list of expected boxes
 * is global, and every call must hold the LVGL lock. */

#include "UI.h"
#include "esp_log.h"
#include "draw_common.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "DRAW_COMMON";

#define DRAW_MAX_ELEMENTS 48

/* What the spec expects for each object of the screen being built, to be compared
 * with LVGL's own result once the layout has been computed. */
typedef struct {
    const char  *id;
    lv_obj_t    *obj;
    int16_t     x, y, w, h;
} draw_expect_t;

static draw_expect_t   expect[DRAW_MAX_ELEMENTS];
static int              expect_count;

static lv_obj_t *track(const char *id, lv_obj_t *obj, int x, int y, int w, int h)
{
    if (expect_count < DRAW_MAX_ELEMENTS)
    {
        expect[expect_count++] = (draw_expect_t){ id, obj, x, y, w, h };
    }
    else
    {
        ESP_LOGE(TAG, "too many elements, %s is not checked", id);
    }
    return obj;
}

/* Plain object: no theme style (no padding, border, shadow or radius), no scrolling. */
static lv_obj_t *plain_obj(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, 0, 0);
    return o;
}

/* A new, empty white screen. Starts a new list of expected boxes. */
lv_obj_t *draw_screen_new(void)
{
    expect_count = 0;

    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_remove_style_all(scr);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(scr, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    return scr;
}

static lv_obj_t *label_new(lv_obj_t *scr, const lv_font_t *font, const char *text, int x, int y)
{
    lv_obj_t *l = lv_label_create(scr);
    lv_obj_remove_style_all(l);
    /* The text goes in before the font: a new label holds LVGL's default text ("Text") and
     * changing the font measures it at once. The icon fonts have no 'T', and they are
     * generated with themselves as fallback, so that lookup never ends (watchdog). */
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_black(), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_pos(l, x, y);
    return l;
}

/* Single-line label (or icon): width and height come from the text and the font. */
lv_obj_t *draw_label(lv_obj_t *scr, const char *id, const lv_font_t *font,
                      const char *text, int x, int y, int w, int h)
{
    return track(id, label_new(scr, font, text, x, y), x, y, w, h);
}

/* Paragraph: fixed width, line breaks by LVGL (plus the explicit '\n' of the text). */
lv_obj_t *draw_label_wrap(lv_obj_t *scr, const char *id, const lv_font_t *font,
                           const char *text, int x, int y, int w, int h)
{
    lv_obj_t *l = label_new(scr, font, text, x, y);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, w);
    return track(id, l, x, y, w, h);
}

/* Solid black rectangle (rules, battery nub, filled segments). */
lv_obj_t *draw_rect(lv_obj_t *scr, const char *id, int x, int y, int w, int h)
{
    lv_obj_t *o = plain_obj(scr, x, y, w, h);
    lv_obj_set_style_bg_color(o, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return track(id, o, x, y, w, h);
}

/* Width in px of a single-line text in this font (what the label box of the spec is made of). */
int draw_text_width(const lv_font_t *font, const char *text)
{
    return (int)lv_text_get_width(text, (uint32_t)strlen(text), font, 0);
}

/* Copies `text` into `buf`, cut with "..." (ASCII: Roboto has no ellipsis glyph) so that it is at most `max_w` px
 * wide in `font`; `text` as it is when it fits. The cut falls on a UTF-8 character boundary. Returns `buf`. */
const char *draw_fit_text(char *buf, size_t len, const lv_font_t *font, const char *text, int max_w)
{
    snprintf(buf, len, "%s", text);
    if (draw_text_width(font, buf) <= max_w)
        return buf;

    size_t n = strlen(buf);
    while (n > 0)
    {
        n--;
        while (n > 0 && (((unsigned char)buf[n]) & 0xC0) == 0x80)
            n--;
        if (n + 4 > len)
            continue;
        memcpy(buf + n, "...", 4);
        if (draw_text_width(font, buf) <= max_w)
            break;
    }
    return buf;
}

/* A transparent plain object: a group whose children are placed relative to it. It exists so that a change of
 * the group invalidates one area of the e-paper and not one per child (each area is one partial refresh). */
lv_obj_t *draw_group(lv_obj_t *scr, const char *id, int x, int y, int w, int h)
{
    return track(id, plain_obj(scr, x, y, w, h), x, y, w, h);
}

/* An untracked label (or icon) at x, y of its parent: for the children of a group. */
lv_obj_t *draw_label_in(lv_obj_t *parent, const lv_font_t *font, const char *text, int x, int y)
{
    return label_new(parent, font, text, x, y);
}

/* Black outline of `border` px drawn inside the box, transparent inside. */
lv_obj_t *draw_frame(lv_obj_t *scr, const char *id, int x, int y, int w, int h, int border)
{
    lv_obj_t *o = plain_obj(scr, x, y, w, h);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(o, lv_color_black(), 0);
    lv_obj_set_style_border_width(o, border, 0);
    lv_obj_set_style_border_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_side(o, LV_BORDER_SIDE_FULL, 0);
    return track(id, o, x, y, w, h);
}

lv_obj_t *draw_logo(lv_obj_t *scr, const char *id, int x, int y, int w, int h)
{
    lv_obj_t *img = lv_image_create(scr);
    lv_obj_remove_style_all(img);
    lv_image_set_src(img, &logo);
    lv_obj_set_pos(img, x, y);
    return track(id, img, x, y, w, h);
}

/* QR code of `size` px on a side, black on white, no border and no quiet-zone margin
 * (the white page around it is the quiet zone). LVGL picks the version and the scale. */
lv_obj_t *draw_qr(lv_obj_t *scr, const char *id, int x, int y, int size, const char *payload)
{
    lv_obj_t *qr = lv_qrcode_create(scr);
    lv_obj_remove_style_all(qr);
    lv_qrcode_set_size(qr, size);
    lv_qrcode_set_dark_color(qr, lv_color_black());
    lv_qrcode_set_light_color(qr, lv_color_white());
    if (lv_qrcode_update(qr, payload, strlen(payload)) != LV_RESULT_OK)
    {
        ESP_LOGE(TAG, "%s: QR encoding failed (%u bytes)", id, (unsigned)strlen(payload));
    }
    lv_obj_set_pos(qr, x, y);
    return track(id, qr, x, y, size, size);
}

/* Object of the last screen built, by the id used in the spec (NULL if unknown). */
lv_obj_t *draw_find(const char *id)
{
    for (int i = 0; i < expect_count; i++)
    {
        if (strcmp(expect[i].id, id) == 0)
            return expect[i].obj;
    }
    return NULL;
}

/* Compares the box of every object with the box the spec gives. Returns the number of
 * differences. Call with the LVGL lock held, after the screen has been built. */
int draw_screen_report(lv_obj_t *scr, const char *name)
{
    int deviations = 0;

    lv_obj_update_layout(scr);

    for (int i = 0; i < expect_count; i++)
    {
        const draw_expect_t *e = &expect[i];
        lv_area_t a;
        lv_obj_get_coords(e->obj, &a);
        int ax = a.x1, ay = a.y1;
        int aw = lv_area_get_width(&a), ah = lv_area_get_height(&a);

        if (ax != e->x || ay != e->y || aw != e->w || ah != e->h)
        {
            deviations++;
            ESP_LOGW(TAG, "[%s] DEVIATION %-15s spec %3d,%3d %3dx%-3d  LVGL %3d,%3d %3dx%-3d",
                     name, e->id, e->x, e->y, e->w, e->h, ax, ay, aw, ah);
        }
    }

    ESP_LOGI(TAG, "[%s] layout check: %d objects, %d deviations from the spec boxes",
             name, expect_count, deviations);
    return deviations;
}
