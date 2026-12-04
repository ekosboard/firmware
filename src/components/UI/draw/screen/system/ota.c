/* Update in progress (OTA)
 * Design spec 2026-12-03, section 3.9 (round 4): ota_progress, ota_unknown, ota_restart, ota_failed.
 * When: the board receives a firmware image (ota_context.c), from the first byte to the restart, or until the
 * update fails. Built by main/ota_screen_task.c, which owns the timing.
 * Data: the percentage = 100 x bytes received / total size (an integer); a total of 0 is "unknown".
 * Every position and size below comes straight from the spec tables.
 *
 * The bar is the only thing that moves. system_screen_ota_set_percent() changes the bar and the number inside
 * one invisible zone (x 40 to 760, y 220 to 304, the zone of the spec) that it invalidates first, so that LVGL
 * sends ONE area to the e-paper (the areas the children invalidate fall inside it): one partial refresh, not
 * one per object. The caller decides how often (every 10 %, never at every block received). */

#include <stdio.h>

#include "UI.h"
#include "icons.h"
#include "draw_common.h"
#include "system_screens.h"

#define BAR_X           46
#define BAR_Y           274
#define BAR_W           708     /* usable width inside the 2 px frame */
#define BAR_H           20
#define STRIPE_COUNT    22

/* The objects of the screen built last (the LVGL lock is held for every call that touches them) */
static lv_obj_t *s_zone;
static lv_obj_t *s_fill;
static lv_obj_t *s_percent;

static void percent_text(char *buf, size_t len, int percent)
{
    snprintf(buf, len, "%d %%", percent);
}

/* The header, the rules and the footer shared by the four states. */
static void common(lv_obj_t *scr, const char *foot_icon, int foot_icon_x, const char *foot_label, int foot_label_w)
{
    draw_icon(scr, "hdr_icon", &symbol_nerdfont_22, ICON_SYSTEM_CLOUD_DOWNLOAD_MD, 40, 45, 22, 23);
    draw_label(scr, "hdr_label", &roboto_bold_18, "UPDATE", 73, 44, 69, 22);
    draw_label(scr, "hdr_brand", &roboto_bold_18, "EKOS", 716, 44, 44, 22);
    /* rule under the header */
    draw_rect(scr, "hdr_rule", 40, 80, 720, 2);
    /* rule above the footer */
    draw_rect(scr, "foot_rule", 40, 400, 720, 2);
    draw_icon(scr, "foot_hint_icon", &symbol_nerdfont_22, foot_icon, foot_icon_x, 418, 22, 23);
    draw_label(scr, "foot_hint_label", &roboto_bold_18, foot_label, 73, 418, foot_label_w, 22);
}

static void bar_fill_set(int percent)
{
    if (percent < 0)
        percent = 0;
    if (percent > 100)
        percent = 100;
    /* 0 % has no fill at all: an object of width 0 is not drawn */
    lv_obj_set_width(s_fill, BAR_W * percent / 100);
    if (percent == 0)
        lv_obj_add_flag(s_fill, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_remove_flag(s_fill, LV_OBJ_FLAG_HIDDEN);
}

/* percent: 0 to 100; negative = unknown total (no number, a fixed strip of segments). */
void system_screen_ota(lv_obj_t *scr, sys_ota_view_t view, int percent)
{
    s_zone = NULL;
    s_fill = NULL;
    s_percent = NULL;

    if (view == SYS_OTA_FAILED)
    {
        draw_icon(scr, "icon", &symbol_nerdfont_96, ICON_SYSTEM_CLOSE, 664, 95, 96, 98);
        draw_icon(scr, "hdr_icon", &symbol_nerdfont_22, ICON_SYSTEM_CLOSE, 40, 45, 22, 23);
        draw_label(scr, "hdr_label", &roboto_bold_18, "UPDATE", 73, 44, 69, 22);
        draw_label(scr, "hdr_brand", &roboto_bold_18, "EKOS", 716, 44, 44, 22);
        draw_rect(scr, "hdr_rule", 40, 80, 720, 2);
        draw_label(scr, "title", &roboto_bold_64, "Update failed", 36, 105, 383, 76);
        draw_label_wrap(scr, "body", &roboto_reg_24, "Nothing was changed: EKOS keeps its current software. Try again from the app.", 40, 224, 620, 60);
        draw_rect(scr, "foot_rule", 40, 400, 720, 2);
        draw_icon(scr, "foot_hint_icon", &symbol_nerdfont_22, ICON_SYSTEM_CHECK, 40, 418, 22, 23);
        draw_label(scr, "foot_hint_label", &roboto_bold_18, "EKOS KEEPS WORKING", 73, 418, 189, 22);
        return;
    }

    /* The zone first, under everything: it is only there to be invalidated (see the header). */
    s_zone = draw_group(scr, "bar_zone", 40, 220, 720, 84);

    if (view == SYS_OTA_RESTART)
    {
        common(scr, ICON_SYSTEM_SYNC, 37, "RESTARTING", 109);
        draw_label(scr, "title", &roboto_bold_96, "Restarting", 34, 97, 449, 113);
        draw_icon(scr, "icon", &symbol_nerdfont_96, ICON_SYSTEM_CHECK, 664, 106, 96, 98);
        draw_label(scr, "caption", &roboto_reg_24, "Update installed", 38, 229, 175, 30);
        draw_label_wrap(scr, "body", &roboto_reg_24, "EKOS starts with its new software in a few seconds.", 40, 326, 620, 30);
        percent = 100;
    }
    else
    {
        common(scr, ICON_SYSTEM_CLOUD_DOWNLOAD_MD, 40, "RESTARTS BY ITSELF WHEN DONE", 289);
        draw_label(scr, "title", &roboto_bold_96, "Updating", 35, 97, 389, 113);
        draw_icon(scr, "icon", &symbol_nerdfont_96, ICON_SYSTEM_SYNC, 677, 106, 96, 98);
        draw_label(scr, "caption", &roboto_reg_24, "Receiving the update", 38, 229, 226, 30);
        draw_label_wrap(scr, "body", &roboto_reg_24, "Keep your EKOS powered until it restarts.", 40, 326, 620, 30);
    }

    draw_frame(scr, "bar_frame", 40, 268, 720, 32, 2);

    if (view == SYS_OTA_UNKNOWN || percent < 0)
    {
        /* 22 segments of 16 x 20 px every 32 px: a fixed pattern, no animation */
        for (int i = 0; i < STRIPE_COUNT; i++)
            draw_rect(scr, "stripe", BAR_X + 32 * i, BAR_Y, 16, BAR_H);
        return;
    }

    s_fill = draw_rect(scr, "bar_fill", BAR_X, BAR_Y, BAR_W * percent / 100, BAR_H);
    bar_fill_set(percent);

    /* The number: a box of the width of "100 %", right aligned, so that it does not move with the digits */
    char text[8];
    percent_text(text, sizeof(text), percent);
    s_percent = draw_label_wrap(scr, "percent", &roboto_bold_32, text, 676, 222, 86, 37);
    lv_obj_set_style_text_align(s_percent, LV_TEXT_ALIGN_RIGHT, 0);
}

/* Moves the bar and the number of the progress screen built last. Returns false when that screen is not the one
 * of the progress state (nothing to move). LVGL lock held by the caller. */
bool system_screen_ota_set_percent(lv_obj_t *scr, int percent)
{
    if (s_zone == NULL || s_fill == NULL || s_percent == NULL || !lv_obj_is_valid(scr) || lv_obj_get_parent(s_zone) != scr)
        return false;

    lv_obj_invalidate(s_zone);          /* first: the changes below then fall inside this one area */
    bar_fill_set(percent);
    char text[8];
    percent_text(text, sizeof(text), percent);
    lv_label_set_text(s_percent, text);
    return true;
}
