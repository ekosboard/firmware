#include "widget/side_bar.h"
#include "side_bar_model.h"
#include "time_format.h"
#include "side_bar_status.h"
#include "UI.h"
#include "font.h"
#include "icons.h"
#include "screen_manager.h"
#include "widget.h"
#include "provider_manager.h"
#include "widget_schedule.h"
#include "esp_log.h"
#include "display/lv_display_private.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

/*
 * Side bar: 80 x 480 on the right edge of the screen, locked (design/SPEC.md 4 and 8.10): the 2 px rule, then three
 * zones that are refreshed alone, STATUS (battery and alert), NAV (the screens) and LAST (the last refresh). It is
 * a snapshot: it says what was true at the last refresh of the e-paper.
 *
 * Two halves, so that the look can change without touching the logic:
 *   - the decisions are side_bar_model.c (pure C, tested on the host);
 *   - this file draws them. Every setter below touches an LVGL object only when its value changes: an object that
 *     does not change sends nothing to the e-paper, which is what lets a zone be refreshed alone.
 *
 * The data of the bar are read again in the refresh pass that already has something to draw (side_bar_refr_start_cb),
 * so that the bar never makes a refresh of its own; the update interval of the template (1 d) only matters for a
 * screen that is not refreshed for a whole day.
 */

static const char *TAG = "WIDGET_SIDE_BAR";

/* ───────────────────────── LVGL helpers ───────────────────────── */

/* A transparent box: no theme style (no padding, border or radius), not scrollable, not clickable. */
static lv_obj_t *side_bar_box(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    return o;
}

/* A one-line label. The text goes in before the font: a new label holds LVGL's default text ("Text") and changing the
 * font measures it at once; the icon fonts have no 'T' and are their own fallback, so that lookup never ends. */
static lv_obj_t *side_bar_label(lv_obj_t *parent, const lv_font_t *font, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_remove_style_all(l);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_black(), 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
    return l;
}

static void side_bar_set_text(lv_obj_t *label, const char *text)
{
    if (strcmp(lv_label_get_text(label), text) != 0)
        lv_label_set_text(label, text);
}

static void side_bar_set_hidden(lv_obj_t *obj, bool hidden)
{
    if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) == hidden)
        return;
    if (hidden)
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

static void side_bar_set_pos(lv_obj_t *obj, int x, int y)
{
    if (lv_obj_get_style_x(obj, LV_PART_MAIN) != x || lv_obj_get_style_y(obj, LV_PART_MAIN) != y)
        lv_obj_set_pos(obj, x, y);
}

static void side_bar_set_text_color(lv_obj_t *label, lv_color_t color)
{
    if (!lv_color_eq(lv_obj_get_style_text_color(label, LV_PART_MAIN), color))
        lv_obj_set_style_text_color(label, color, 0);
}

static void side_bar_set_font(lv_obj_t *label, const lv_font_t *font)
{
    if (lv_obj_get_style_text_font(label, LV_PART_MAIN) != font)
        lv_obj_set_style_text_font(label, font, 0);
}

/* A label as wide as the useful column (x 2 to 80), text centred in it: the centre is the one of the SPEC (x = 761). */
static lv_obj_t *side_bar_column_label(lv_obj_t *parent, const lv_font_t *font, const char *text)
{
    lv_obj_t *l = side_bar_label(parent, font, text);
    lv_obj_set_width(l, SIDE_BAR_WIDTH - SIDE_BAR_RULE_W);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    return l;
}

/* The x of a label that holds one character so that the ink of the character, not its advance, is centred on `centre`
 * (the digits of the design are placed that way: a "1" is not as wide as its advance). */
static int side_bar_ink_x(const lv_font_t *font, uint32_t letter, int centre)
{
    lv_font_glyph_dsc_t g;

    if (!lv_font_get_glyph_dsc(font, &g, letter, 0))
        return centre - SIDE_BAR_BOX / 2;
    return side_bar_ink_left(centre, g.box_w) - g.ofs_x;
}

/* ───────────────────────── geometry lock ───────────────────────── */

/* The bar is locked: 80 x 480 at x = 720 whatever an instance file or a PUT says (an instance written before this
 * template kept 64 x 454 at (728, 8)). The widget keeps the real values, so that the layout API tells the truth. */
static void side_bar_lock_geometry(widget_t *widget)
{
    static bool s_warned = false;

    if (widget->pos_x == SIDE_BAR_X && widget->pos_y == SIDE_BAR_Y &&
            widget->width == SIDE_BAR_WIDTH && widget->height == SIDE_BAR_HEIGHT)
        return;

    if (!s_warned)
    {
        ESP_LOGW(TAG, "the bar is locked at %d,%d %dx%d: ignoring %u,%u %ux%u", SIDE_BAR_X, SIDE_BAR_Y, SIDE_BAR_WIDTH,
                SIDE_BAR_HEIGHT, (unsigned)widget->pos_x, (unsigned)widget->pos_y, (unsigned)widget->width,
                (unsigned)widget->height);
        s_warned = true;
    }
    widget->pos_x = SIDE_BAR_X;
    widget->pos_y = SIDE_BAR_Y;
    widget->width = SIDE_BAR_WIDTH;
    widget->height = SIDE_BAR_HEIGHT;
}

/* ───────────────────────── which screens ───────────────────────── */

static int side_bar_screen_index(const display_t *display, const lv_obj_t *lv_screen)
{
    for (int i = 0; i < MAX_SCREEN; i++)
    {
        if (display->screen[i].lv_screen == lv_screen)
            return i;
    }
    return -1;
}

/* The screens that have widgets, in order (at most SIDE_BAR_MAX_SCREENS). */
static int side_bar_screens(const display_t *display, uint8_t *screens)
{
    bool configured[MAX_SCREEN];

    for (int i = 0; i < MAX_SCREEN; i++)
        configured[i] = display->screen[i].widget_display_list != NULL;
    return side_bar_nav_collect(configured, MAX_SCREEN, screens, SIDE_BAR_MAX_SCREENS);
}

/* The screen that carries the bar: the one it says is current. */
static int side_bar_current_screen(const display_t *display, const widget_t *widget)
{
    int cur = (widget->lv_obj != NULL) ? side_bar_screen_index(display, lv_obj_get_screen(widget->lv_obj)) : -1;
    return (cur >= 0) ? cur : (int)display->active_screen;
}

/* ───────────────────────── NAV ───────────────────────── */

/* Touch zones exist on the GT911 variant only; the drawing is the same on both (SPEC 4). */
#ifdef CONFIG_USE_GT911
static const int8_t s_tap_kind[SIDE_BAR_MAX_SCREENS + 2] = {
    0, 1, 2, SIDE_BAR_TAP_PREV, SIDE_BAR_TAP_NEXT
};

/* Under the LVGL lock (the LVGL task). notify_screen_manager() does not block. A tap does what the buttons do:
 * DRAW_ONLY draws the widgets of a screen that was never drawn, then loads it. */
static void side_bar_tap_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED)
        return;

    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_SIDE_BAR, &widget) != ESP_OK || !widget_is_drawn(widget))
        return;

    const display_t *display = get_main_display();
    uint8_t screens[SIDE_BAR_MAX_SCREENS];
    int n = side_bar_screens(display, screens);
    int target = side_bar_tap_target(screens, n, side_bar_current_screen(display, widget),
            *(const int8_t *)lv_event_get_user_data(e));

    if (target < 0)
        return;
    ESP_LOGI(TAG, "tap: screen %d", target);
    notify_screen_manager(SCREEN_ACTION_DRAW_ONLY, (uint8_t)target);
}

static lv_obj_t *side_bar_tap_zone(lv_obj_t *parent, const int8_t *kind)
{
    lv_obj_t *z = side_bar_box(parent, 0, 0, SIDE_BAR_WIDTH, SIDE_BAR_TAP_CASE_H);
    lv_obj_add_flag(z, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(z, side_bar_tap_cb, LV_EVENT_CLICKED, (void *)kind);
    return z;
}

static void side_bar_place_tap(lv_obj_t *zone, const side_bar_rect_t *r, bool visible)
{
    if (zone == NULL)
        return;
    side_bar_set_hidden(zone, !visible);
    if (visible)
    {
        side_bar_set_pos(zone, r->x, r->y - SIDE_BAR_NAV_Y);
        if (lv_obj_get_height(zone) != r->h)
            lv_obj_set_height(zone, r->h);
    }
}
#endif

static void side_bar_build_nav(side_bar_t *c, lv_obj_t *bar)
{
    c->nav = side_bar_box(bar, 0, SIDE_BAR_NAV_Y, SIDE_BAR_WIDTH, SIDE_BAR_NAV_H);

#ifdef CONFIG_USE_GT911
    /* the zones of the arrows first, those of the boxes after: they overlap by 9 px (48 and 56 high around centres
     * 43 px apart) and the box is the one that is created last, so it gets the tap in the overlap */
    c->tap_prev = side_bar_tap_zone(c->nav, &s_tap_kind[3]);
    c->tap_next = side_bar_tap_zone(c->nav, &s_tap_kind[4]);
    for (int i = 0; i < SIDE_BAR_MAX_SCREENS; i++)
        c->tap_case[i] = side_bar_tap_zone(c->nav, &s_tap_kind[i]);
#endif

    c->prev = side_bar_column_label(c->nav, &symbol_nerdfont_22, ICON_SYSTEM_TRIANGLE_UP);
    c->next = side_bar_column_label(c->nav, &symbol_nerdfont_22, ICON_SYSTEM_TRIANGLE_DOWN);
    side_bar_set_pos(c->prev, SIDE_BAR_RULE_W, 0);
    side_bar_set_pos(c->next, SIDE_BAR_RULE_W, 0);

    c->frame = side_bar_box(c->nav, 0, 0, SIDE_BAR_BOX, SIDE_BAR_BOX);
    lv_obj_set_style_border_color(c->frame, lv_color_black(), 0);
    lv_obj_set_style_border_width(c->frame, SIDE_BAR_BOX_BORDER, 0);
    lv_obj_set_style_border_opa(c->frame, LV_OPA_COVER, 0);
    lv_obj_set_style_border_side(c->frame, LV_BORDER_SIDE_FULL, 0);
    lv_obj_set_style_bg_opa(c->frame, LV_OPA_TRANSP, 0);

    for (int i = 0; i < SIDE_BAR_MAX_SCREENS; i++)
    {
        char digit[2] = { (char)('1' + i), '\0' };

        c->num[i] = side_bar_label(c->nav, &roboto_reg_28, digit);
    }
}

/* n screens on offer, `rank` the position of the one that is shown (-1: none of them). */
static void side_bar_apply_nav(side_bar_t *c, int n, int rank)
{
    side_bar_nav_t g;
    side_bar_nav_layout(n, &g);

    side_bar_set_hidden(c->prev, !g.show);
    side_bar_set_hidden(c->next, !g.show);
    side_bar_set_hidden(c->frame, !g.show || rank < 0);

    if (g.show)
    {
        const int box_x = SIDE_BAR_CENTER_X - SIDE_BAR_BOX / 2;

        side_bar_set_pos(c->prev, SIDE_BAR_RULE_W,
                g.up_cy - lv_font_get_line_height(&symbol_nerdfont_22) / 2 - SIDE_BAR_NAV_Y);
        side_bar_set_pos(c->next, SIDE_BAR_RULE_W,
                g.down_cy - lv_font_get_line_height(&symbol_nerdfont_22) / 2 - SIDE_BAR_NAV_Y);
        if (rank >= 0)
            side_bar_set_pos(c->frame, box_x, g.box_cy[rank] - SIDE_BAR_BOX / 2 - SIDE_BAR_NAV_Y);
    }

    for (int i = 0; i < SIDE_BAR_MAX_SCREENS; i++)
    {
        bool on = g.show && i < g.n;

        side_bar_set_hidden(c->num[i], !on);
        if (!on)
            continue;

        /* the current box: bold, in its frame; the others: regular */
        const lv_font_t *font = (i == rank) ? &roboto_bold_28 : &roboto_reg_28;
        side_bar_set_font(c->num[i], font);
        side_bar_set_pos(c->num[i], side_bar_ink_x(font, (uint32_t)('1' + i), SIDE_BAR_CENTER_X),
                g.box_cy[i] - lv_font_get_line_height(font) / 2 - SIDE_BAR_NAV_Y);
    }

#ifdef CONFIG_USE_GT911
    side_bar_place_tap(c->tap_prev, &g.tap_up, g.show);
    side_bar_place_tap(c->tap_next, &g.tap_down, g.show);
    for (int i = 0; i < SIDE_BAR_MAX_SCREENS; i++)
        side_bar_place_tap(c->tap_case[i], &g.tap_case[i], g.show && i < g.n);
#endif
}

/* ───────────────────────── STATUS: the battery ───────────────────────── */

static void side_bar_build_status(side_bar_t *c, lv_obj_t *bar)
{
    c->status = side_bar_box(bar, 0, SIDE_BAR_STATUS_Y, SIDE_BAR_WIDTH, SIDE_BAR_STATUS_H);

    /* the cell first, so that the glyph and the text are drawn over it */
    c->bat_cell = side_bar_box(c->status, SIDE_BAR_BAT_CELL_X, SIDE_BAR_BAT_CELL_Y - SIDE_BAR_STATUS_Y,
            SIDE_BAR_BAT_CELL_W, SIDE_BAR_BAT_CELL_H);
    lv_obj_set_style_bg_color(c->bat_cell, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(c->bat_cell, LV_OPA_COVER, 0);
    lv_obj_add_flag(c->bat_cell, LV_OBJ_FLAG_HIDDEN);

    c->bat_icon = side_bar_label(c->status, &symbol_nerdfont_24, ICON_BATTERY_BATTERY_EMPTY);
    c->bat_pct = side_bar_label(c->status, &roboto_bold_16, "--%");

    c->alert = side_bar_label(c->status, &symbol_nerdfont_28, ICON_SYSTEM_GEAR);
    side_bar_set_pos(c->alert, SIDE_BAR_ALERT_X, SIDE_BAR_ALERT_Y - SIDE_BAR_STATUS_Y);
    lv_obj_add_flag(c->alert, LV_OBJ_FLAG_HIDDEN);
}

/* What the battery provider says, or "no reading": the provider is missing, in error or has no value. */
static void side_bar_read_battery(side_bar_battery_t *b)
{
    const provider_data_t *data = NULL;
    float pct = 0.0f;
    bool known = provider_get("battery", &data) == ESP_OK && data != NULL && data->status == PROVIDER_STATUS_OK &&
            provider_data_get_float(data, "battery_pct", &pct) == ESP_OK;

    side_bar_battery_state(known, pct, b);
}

static void side_bar_apply_battery(side_bar_t *c, const side_bar_battery_t *b)
{
    char glyph[5];
    int icon_x, text_x;
    lv_color_t ink = b->inverted ? lv_color_white() : lv_color_black();

    side_bar_utf8(b->glyph, glyph);
    side_bar_set_text(c->bat_icon, glyph);
    side_bar_set_text(c->bat_pct, b->text);
    side_bar_set_text_color(c->bat_icon, ink);
    side_bar_set_text_color(c->bat_pct, ink);
    side_bar_set_hidden(c->bat_cell, !b->inverted);

    side_bar_battery_layout(lv_text_get_width(b->text, strlen(b->text), &roboto_bold_16, 0), &icon_x, &text_x);
    side_bar_set_pos(c->bat_icon, icon_x, SIDE_BAR_BAT_ICON_Y - SIDE_BAR_STATUS_Y);
    side_bar_set_pos(c->bat_pct, text_x, SIDE_BAR_BAT_TEXT_Y - SIDE_BAR_STATUS_Y);
}

/* The alert box: the Wi-Fi alert, else the gear, else nothing (the model decides, the flags are side_bar_status.h). */
static void side_bar_apply_alert(side_bar_t *c)
{
    side_bar_alert_t alert = side_bar_alert_choose(side_bar_status_config(), side_bar_status_sync_failed());

    if (alert != SIDE_BAR_ALERT_NONE)
    {
        char glyph[5];

        side_bar_utf8(side_bar_alert_glyph(alert), glyph);
        side_bar_set_text(c->alert, glyph);
    }
    side_bar_set_hidden(c->alert, alert == SIDE_BAR_ALERT_NONE);
}

/* ───────────────────────── LAST: the last refresh ───────────────────────── */

static void side_bar_build_last(side_bar_t *c, lv_obj_t *bar)
{
    c->last = side_bar_box(bar, 0, SIDE_BAR_LAST_Y, SIDE_BAR_WIDTH, SIDE_BAR_LAST_H);
    c->last_icon = side_bar_label(c->last, &symbol_nerdfont_16, ICON_SYSTEM_REFRESH);
    c->last_time = side_bar_label(c->last, &roboto_reg_16, "--:--");
    c->last_date = side_bar_label(c->last, &roboto_reg_14, "--");
}

/* The time the screen will show once this refresh is over: the same one as the clock widgets draw (the end of the
 * refresh, a few seconds after now), so that the bar and a clock on the screen agree to the minute. */
static void side_bar_read_last(side_bar_last_t *l)
{
    bool synced = widget_schedule_time_is_synced();
    time_t shown = widget_schedule_display_time();
    struct tm local;

    localtime_r(&shown, &local);
    side_bar_last_state(synced, &local, time_format_current(), l);
}

static void side_bar_apply_last(side_bar_t *c, const side_bar_last_t *l)
{
    int icon_x, time_x, date_x;

    side_bar_set_text(c->last_time, l->time);
    side_bar_set_text(c->last_date, l->date);
    side_bar_last_layout(lv_text_get_width(l->time, strlen(l->time), &roboto_reg_16, 0),
            lv_text_get_width(l->date, strlen(l->date), &roboto_reg_14, 0), &icon_x, &time_x, &date_x);
    side_bar_set_pos(c->last_icon, icon_x, SIDE_BAR_LAST_ICON_Y - SIDE_BAR_LAST_Y);
    side_bar_set_pos(c->last_time, time_x, SIDE_BAR_LAST_TIME_Y - SIDE_BAR_LAST_Y);
    side_bar_set_pos(c->last_date, date_x, SIDE_BAR_LAST_DATE_Y - SIDE_BAR_LAST_Y);
}

/* ───────────────────────── build and refresh ───────────────────────── */

static void side_bar_build(lv_obj_t *screen, widget_t *widget, side_bar_t *c)
{
    memset(c, 0, sizeof(*c));

    widget->lv_obj = side_bar_box(screen, SIDE_BAR_X, SIDE_BAR_Y, SIDE_BAR_WIDTH, SIDE_BAR_HEIGHT);
    widget->child = c;
    lv_obj_set_style_bg_color(widget->lv_obj, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(widget->lv_obj, LV_OPA_COVER, 0);

    c->rule = side_bar_box(widget->lv_obj, 0, 0, SIDE_BAR_RULE_W, SIDE_BAR_HEIGHT);
    lv_obj_set_style_bg_color(c->rule, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(c->rule, LV_OPA_COVER, 0);

    side_bar_build_status(c, widget->lv_obj);
    side_bar_build_nav(c, widget->lv_obj);
    side_bar_build_last(c, widget->lv_obj);
}

/* The STATUS zone alone: the battery and the alert box. Under the LVGL lock, widget drawn. */
static void side_bar_refresh_status(side_bar_t *c)
{
    side_bar_battery_t battery;

    side_bar_read_battery(&battery);
    side_bar_apply_battery(c, &battery);
    side_bar_apply_alert(c);
}

/* Reads what the bar shows and brings the objects in line; an object whose value did not change is not touched.
 * Under the LVGL lock, widget drawn. */
static void side_bar_refresh(widget_t *widget, side_bar_t *c)
{
    const display_t *display = get_main_display();
    uint8_t screens[SIDE_BAR_MAX_SCREENS];
    int n = side_bar_screens(display, screens);
    int rank = side_bar_nav_rank(screens, n, side_bar_current_screen(display, widget));
    side_bar_last_t last;

    side_bar_read_last(&last);
    side_bar_refresh_status(c);
    side_bar_apply_nav(c, n, rank);
    side_bar_apply_last(c, &last);
}

/* ───────────────────────── refresh pass ───────────────────────── */

/* The display is about to refresh: the bar reads its data again, in this pass, only when the pass has something
 * to draw (inv_p > 0) and the bar is on the screen that is shown. A pass with nothing to draw is what LVGL runs once
 * more after a change made in the previous one: it must not move anything. */
static void side_bar_refr_start_cb(lv_event_t *e)
{
    const lv_display_t *disp = lv_event_get_target(e);
    widget_t *widget = NULL;

    if (disp == NULL || disp->inv_p == 0)
        return;
    if (get_widget_by_type(WIDGET_TYPE_SIDE_BAR, &widget) != ESP_OK || !widget_is_drawn(widget))
        return;
    if (lv_screen_active() != lv_obj_get_screen(widget->lv_obj))
        return;

    side_bar_refresh(widget, (side_bar_t *)widget->child);
}

/* How long a task that asks for a refresh of the STATUS zone waits for the LVGL lock: the LVGL task keeps it for the
 * whole flush to the e-paper, which is a few seconds. Past that the answer is not lost: the next refresh says it. */
#define SIDE_BAR_LOCK_MS    15000

/* The flags of side_bar_status.h changed and the bar was asked to say so now (the board enters config mode while the
 * widgets are on the display): the zone is read again, here, and LVGL sends its area to the e-paper alone. Called
 * from a task of the firmware, not from the LVGL task. */
static void side_bar_status_listener(void)
{
    widget_t *widget = NULL;

    if (!lvgl_lock(SIDE_BAR_LOCK_MS))
    {
        ESP_LOGW(TAG, "LVGL busy: the alert box will change at the next refresh");
        return;
    }
    if (get_widget_by_type(WIDGET_TYPE_SIDE_BAR, &widget) == ESP_OK && widget_is_drawn(widget) &&
            lv_screen_active() == lv_obj_get_screen(widget->lv_obj))
        side_bar_refresh_status((side_bar_t *)widget->child);
    lvgl_unlock();
}

/* True when the bar is drawn on the LVGL screen that the display shows: the bar then carries the gear of config mode
 * itself (SPEC 4.2) and nothing else needs to. The same test as the two functions above. Takes the LVGL lock (bounded). */
bool widget_side_bar_on_active_screen(void)
{
    widget_t *widget = NULL;
    bool on = false;

    if (!lvgl_lock(SIDE_BAR_LOCK_MS))
        return false;
    if (get_widget_by_type(WIDGET_TYPE_SIDE_BAR, &widget) == ESP_OK && widget_is_drawn(widget) &&
            lv_screen_active() == lv_obj_get_screen(widget->lv_obj))
        on = true;
    lvgl_unlock();
    return on;
}

static bool s_listening = false;

static void side_bar_listen(bool on)
{
    lv_display_t *disp = get_main_display()->lv_display;

    if (disp == NULL || on == s_listening)
        return;
    if (on)
        lv_display_add_event_cb(disp, side_bar_refr_start_cb, LV_EVENT_REFR_START, NULL);
    else
        lv_display_remove_event_cb_with_user_data(disp, side_bar_refr_start_cb, NULL);
    side_bar_status_set_listener(on ? side_bar_status_listener : NULL);
    s_listening = on;
}

/* ───────────────────────── widget API ───────────────────────── */

esp_err_t widget_side_bar_draw(lv_obj_t *screen)
{
    static side_bar_t s_child;
    widget_t *widget = NULL;

    if (get_widget_by_type(WIDGET_TYPE_SIDE_BAR, &widget) != ESP_OK)
        return ESP_FAIL;

    side_bar_lock_geometry(widget);
    side_bar_build(screen, widget, &s_child);
    side_bar_refresh(widget, &s_child);     /* the first image already says what is true */
    side_bar_listen(true);
    return ESP_OK;
}

esp_err_t widget_side_bar_erase(void)
{
    widget_t *widget = NULL;

    if (get_widget_by_type(WIDGET_TYPE_SIDE_BAR, &widget) != ESP_OK)
        return ESP_FAIL;

    side_bar_listen(false);
    if (widget->lv_obj != NULL)
        lv_obj_delete(widget->lv_obj);
    widget->lv_obj = NULL;
    widget->child = NULL;
    return ESP_OK;
}

esp_err_t widget_side_bar_update(void)
{
    widget_t *widget = NULL;

    if (get_widget_by_type(WIDGET_TYPE_SIDE_BAR, &widget) != ESP_OK)
        return ESP_FAIL;
    if (!widget_is_drawn(widget))
        return ESP_FAIL;

    side_bar_lock_geometry(widget);
    side_bar_refresh(widget, (side_bar_t *)widget->child);
    return ESP_OK;
}

/* Always ESP_OK: the bar is not a data widget, and the update manager counts a failure as "no data" for the screen. */
esp_err_t widget_side_bar_update_data(void)
{
    widget_t *widget = NULL;

    if (get_widget_by_type(WIDGET_TYPE_SIDE_BAR, &widget) != ESP_OK)
        return ESP_FAIL;
    if (!widget_is_drawn(widget))
        return ESP_FAIL;

    side_bar_refresh(widget, (side_bar_t *)widget->child);
    return ESP_OK;
}
