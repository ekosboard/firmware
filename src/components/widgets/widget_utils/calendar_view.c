#include "calendar_view.h"
#include "widget.h"
#include "widget_frame.h"
#include "font.h"
#include "time_format.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

/* The code of this file is the drawing of apple_calendar.c as it was (same calls, same values, same order). Only the
 * source of the events changed: an accessor instead of the array of the widget. tests/host/test_calendar_view.c checks
 * with a recording stub of LVGL that the calls are the same as the old function made. */

/* Formats a date for the title of a day: "Monday 18 June" */
static void format_day_header(time_t t, char *out_buf, size_t out_buf_len)
{
    struct tm *tm_local = localtime(&t);
    strftime(out_buf, out_buf_len, "%A %d %B", tm_local);
    // Capitalise la première lettre (strftime renvoie en minuscules sur Newlib)
    if (out_buf[0] >= 'a' && out_buf[0] <= 'z')
        out_buf[0] -= 32;
}

/* Formats the hours "HH:MM\nHH:MM" (start\nend) or "" if all_day. In 12 h "9:00 AM\n10:30 AM": the label is 80 px wide,
 * "12:00 AM" takes 77 in this font and the space before AM is a no-break one, so the line never wraps there. */
static void format_event_hours(const calendar_view_item_t *ev, char *out_buf, size_t out_buf_len)
{
    if (ev->all_day)
    {
        out_buf[0] = '\0';
        return;
    }
    const time_format_t fmt = time_format_current();
    struct tm tm_start, tm_end;
    char start[TIME_FORMAT_BUF], end_s[TIME_FORMAT_BUF];
    localtime_r(&ev->dtstart, &tm_start);
    time_format_hm(start, sizeof(start), tm_start.tm_hour, tm_start.tm_min, fmt);
    localtime_r(&ev->dtend, &tm_end);
    time_format_hm(end_s, sizeof(end_s), tm_end.tm_hour, tm_end.tm_min, fmt);
    snprintf(out_buf, out_buf_len, "%s\n%s", start, end_s);
}

/* Compare deux time_t pour vérifier s'ils tombent le même jour calendaire. */
static bool same_day(time_t a, time_t b)
{
    struct tm ta, tb;
    localtime_r(&a, &ta);
    localtime_r(&b, &tb);
    return ta.tm_year == tb.tm_year &&
        ta.tm_mon  == tb.tm_mon  &&
        ta.tm_mday == tb.tm_mday;
}

void calendar_view_message(lv_obj_t *content, const char *text)
{
    // Nettoie les enfants existants sans supprimer le container parent
    lv_obj_clean(content);

    lv_obj_t *lbl = lv_label_create(content);
    lv_label_set_text(lbl, text);
    lv_obj_set_style_text_font(lbl, &roboto_reg_18, LV_PART_MAIN | LV_STATE_DEFAULT);
}

void calendar_view_render(lv_obj_t *parent, int count, calendar_view_item_fn get, const void *ctx)
{
    if (count <= 0)
    {
        calendar_view_message(parent, "No upcoming events");
        return;
    }

    // Nettoie les enfants existants sans supprimer le container parent
    lv_obj_clean(parent);

    time_t current_day = 0; // sentinelle "pas encore de jour en cours"

    for (int i = 0; i < count; i++)
    {
        calendar_view_item_t item;
        get(ctx, i, &item);
        const calendar_view_item_t *ev = &item;

        /* --- En-tête de jour si on change de journée --- */
        if (!same_day(current_day, ev->day))
        {
            current_day = ev->day;

            char day_str[48];
            format_day_header(current_day, day_str, sizeof(day_str));

            lv_obj_t *day_container = lv_obj_create(parent);
            lv_obj_set_width(day_container, LV_PCT(100));
            lv_obj_set_height(day_container, LV_SIZE_CONTENT);
            lv_obj_set_style_pad_all(day_container, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_pad_bottom(day_container, 6, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_margin_all(day_container, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_bg_opa(day_container, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_border_width(day_container, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_radius(day_container, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_layout(day_container, LV_LAYOUT_FLEX, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_flex_flow(day_container, LV_FLEX_FLOW_COLUMN, LV_PART_MAIN | LV_STATE_DEFAULT);

            lv_obj_t *day_title = lv_label_create(day_container);
            lv_label_set_text(day_title, day_str);
            lv_obj_set_style_text_font(day_title, &roboto_bold_24, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_pad_bottom(day_title, 4, LV_PART_MAIN | LV_STATE_DEFAULT);

            /* Events container sous ce titre de jour */
            lv_obj_t *events_container = lv_obj_create(day_container);
            lv_obj_set_width(events_container, LV_PCT(100));
            lv_obj_set_height(events_container, LV_SIZE_CONTENT);
            lv_obj_set_style_pad_all(events_container, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_pad_row(events_container, 4, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_margin_all(events_container, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_bg_opa(events_container, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_border_width(events_container, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_radius(events_container, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_layout(events_container, LV_LAYOUT_FLEX, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_flex_flow(events_container, LV_FLEX_FLOW_COLUMN, LV_PART_MAIN | LV_STATE_DEFAULT);

            /* On ajoute les event_rows à events_container : une boucle interne sur tous les events
             * du même jour, puis on avance i en conséquence. */
            int j = i;
            while (j < count)
            {
                calendar_view_item_t item_j;
                get(ctx, j, &item_j);
                if (!same_day(ev->day, item_j.day))
                    break;
                const calendar_view_item_t *ev_j = &item_j;

                lv_obj_t *event_row = lv_obj_create(events_container);
                lv_obj_set_width(event_row, LV_PCT(100));
                lv_obj_set_height(event_row, LV_SIZE_CONTENT);
                lv_obj_set_style_pad_all(event_row, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_style_pad_left(event_row, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_style_pad_right(event_row, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_style_pad_top(event_row, 4, LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_style_pad_bottom(event_row, 4, LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_style_margin_all(event_row, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_style_bg_opa(event_row, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_style_border_color(event_row, lv_color_hex(0xff000000), LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_style_border_width(event_row, 1, LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_style_border_side(event_row, LV_BORDER_SIDE_BOTTOM, LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_style_border_opa(event_row, LV_OPA_30, LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_style_radius(event_row, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_style_layout(event_row, LV_LAYOUT_FLEX, LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_style_flex_flow(event_row, LV_FLEX_FLOW_ROW, LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_flex_align(event_row,
                        LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);

                /* Heures (colonne gauche) */
                char hours_str[2 * TIME_FORMAT_BUF];
                format_event_hours(ev_j, hours_str, sizeof(hours_str));

                if (hours_str[0] != '\0')
                {
                    lv_obj_t *lbl_hours = lv_label_create(event_row);
                    lv_label_set_text(lbl_hours, hours_str);
                    lv_obj_set_style_text_font(lbl_hours, &roboto_reg_18, LV_PART_MAIN | LV_STATE_DEFAULT);
                    lv_obj_set_width(lbl_hours, 80); // largeur fixe pour aligner les titres
                }

                /* Titre de l'événement (colonne droite) */
                lv_obj_t *lbl_summary = lv_label_create(event_row);
                lv_label_set_text(lbl_summary, (ev_j->summary && ev_j->summary[0]) ? ev_j->summary : "(untitled)");
                lv_obj_set_style_text_font(lbl_summary, &roboto_bold_22, LV_PART_MAIN | LV_STATE_DEFAULT);
                lv_obj_set_flex_grow(lbl_summary, 1);
                lv_label_set_long_mode(lbl_summary, LV_LABEL_LONG_DOT);

                j++;
            }

            /* La boucle externe reprend à j (premier event du jour suivant).
             * On décrémente pour compenser le i++ de la boucle for. */
            i = j - 1;
        }
    }
}

esp_err_t calendar_view_create(lv_obj_t *screen, widget_t *widget, lv_obj_t **content, const char *initial_text)
{
    widget->lv_obj = lv_obj_create(screen);
    lv_obj_set_pos(widget->lv_obj, widget->pos_x, widget->pos_y);
    lv_obj_set_size(widget->lv_obj, widget->width, widget->height);
    lv_obj_set_style_pad_all(widget->lv_obj, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(widget->lv_obj, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_layout(widget->lv_obj, LV_LAYOUT_FLEX, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_flex_flow(widget->lv_obj, LV_FLEX_FLOW_COLUMN, LV_PART_MAIN | LV_STATE_DEFAULT);
    /* What the old border took stays reserved: 8 px of padding and, on the right and at the bottom, the width of the frame
     * besides. The frame is drawn inside that room (or not, for a big box): the content is where it always was. */
    lv_obj_set_style_border_width(widget->lv_obj, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_right(widget->lv_obj, 8 + WIDGET_FRAME_WIDTH, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_bottom(widget->lv_obj, 8 + WIDGET_FRAME_WIDTH, LV_PART_MAIN | LV_STATE_DEFAULT);
    widget_frame_apply(widget->lv_obj, widget->width, widget->height);   /* bottom and right frame, inside the box */

    *content = lv_obj_create(widget->lv_obj);
    lv_obj_set_width(*content, LV_PCT(100));
    lv_obj_set_flex_grow(*content, 1);
    lv_obj_set_style_pad_all(*content, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_row(*content, 12, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_margin_all(*content, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(*content, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(*content, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(*content, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_layout(*content, LV_LAYOUT_FLEX, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_flex_flow(*content, LV_FLEX_FLOW_COLUMN, LV_PART_MAIN | LV_STATE_DEFAULT);

    // Affichage initial (les données arrivent via update_data)
    lv_obj_t *lbl_loading = lv_label_create(*content);
    lv_label_set_text(lbl_loading, initial_text);
    lv_obj_set_style_text_font(lbl_loading, &roboto_reg_18, LV_PART_MAIN | LV_STATE_DEFAULT);

    return ESP_OK;
}

void calendar_view_set_frame(widget_t *widget, lv_obj_t *content, cal_view_t view)
{
    if (widget->lv_obj == NULL)
        return;
    if (view == CAL_VIEW_LIST)
    {
        lv_obj_set_style_pad_all(widget->lv_obj, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_pad_right(widget->lv_obj, 8 + WIDGET_FRAME_WIDTH, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_pad_bottom(widget->lv_obj, 8 + WIDGET_FRAME_WIDTH, LV_PART_MAIN | LV_STATE_DEFAULT);
        widget_frame_apply(widget->lv_obj, widget->width, widget->height);
        lv_obj_set_width(content, LV_PCT(100));
        lv_obj_set_flex_grow(content, 1);
        lv_obj_set_style_layout(content, LV_LAYOUT_FLEX, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_flex_flow(content, LV_FLEX_FLOW_COLUMN, LV_PART_MAIN | LV_STATE_DEFAULT);
        return;
    }
    /* A week needs at least 480 x 320, which is a big box: it has no frame. widget_frame_apply() keeps the content area of
     * the box, so the padding is set to zero first and the frame (none here) is applied on that. */
    lv_obj_set_style_pad_all(widget->lv_obj, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(widget->lv_obj, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    widget_frame_apply(widget->lv_obj, widget->width, widget->height);
    lv_obj_set_flex_grow(content, 0);
    lv_obj_set_style_layout(content, LV_LAYOUT_NONE, LV_PART_MAIN | LV_STATE_DEFAULT);
    /* The size in the style may already be the right one (the week before the list): LVGL then sees no change, and the content keeps
     * the height the flex layout of the list gave it, 20 px short (what the padding of the list took). The layout is run now. */
    lv_obj_set_size(content, widget->width, widget->height);
    lv_obj_update_layout(widget->lv_obj);                /* now: the next call can still see the flex layout of the list */
}
