/* The shared drawing of the calendar widgets against the drawing apple_calendar had before it was moved
 * (reference/apple_calendar_fca14a7.c, the file of `dev` fca14a7, unchanged): both are run on the same events with a
 * stub of LVGL that records every call, and the recordings must be identical, call for call.
 * Built by run-view.sh. Exit status 0 = identical. */
#include "calendar_view.h"
#include "time_format.h"
#include "widget/apple_calendar.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the old file, included so that its static functions can be called */
#include "reference/apple_calendar_fca14a7.c"

/* what the old file links to */
esp_err_t https_request_raw(const char *url, int method, const http_header_t *h, int n, const char *body, int body_len,
        char **out, int *status, int *len)
{ (void)url; (void)method; (void)h; (void)n; (void)body; (void)body_len; (void)out; (void)status; (void)len; return ESP_FAIL; }
esp_err_t caldav_xml_parse_multistatus(const char *x, int l, caldav_raw_event_t *o, size_t *c)
{ (void)x; (void)l; (void)o; (void)c; return ESP_FAIL; }
void caldav_xml_free_raw_events(caldav_raw_event_t *e, size_t c) { (void)e; (void)c; }
esp_err_t caldav_ical_parse_event(char *d, caldav_event_t *e) { (void)d; (void)e; return ESP_FAIL; }
const char *widget_config_list_get_value(widget_config_t *h, const char *k) { (void)h; (void)k; return NULL; }

static widget_t g_widget = { .type = WIDGET_TYPE_APPLE_CALENDAR, .pos_x = 8, .pos_y = 8, .width = 704, .height = 464 };
esp_err_t get_widget_by_type(const widget_type_t type, widget_t **w)
{
    (void)type;
    *w = &g_widget;
    return ESP_OK;
}

static void get_item(const void *ctx, int index, calendar_view_item_t *out)
{
    const apple_calendar_t *child = ctx;
    const caldav_event_t *ev = &child->events[index];
    out->dtstart = ev->dtstart;
    out->dtend = ev->dtend;
    out->all_day = ev->all_day;
    out->day = ev->dtstart;
    out->summary = ev->summary;
}

static int g_failed, g_checks;

static char *dup_trace(void)
{
    return strdup(stub_trace());
}

static void compare(const char *what, const char *a, const char *b)
{
    g_checks++;
    if (strcmp(a, b) == 0)
        return;
    g_failed++;
    const char *p = a, *q = b;
    int line = 1;
    while (*p && *q && *p == *q)
    {
        if (*p == '\n')
            line++;
        p++;
        q++;
    }
    printf("FAIL %s: the recordings differ at line %d\n  old: %.80s\n  new: %.80s\n", what, line, p, q);
}

/* A copy of a trace without the lines that begin with one of the prefixes (NULL ends the list). */
static char *without(const char *trace, const char *const *prefixes)
{
    char *out = malloc(strlen(trace) + 1), *w = out;
    for (const char *p = trace; *p;)
    {
        const char *end = strchr(p, '\n');
        size_t len = end ? (size_t)(end - p) + 1 : strlen(p);
        bool drop = false;
        for (int i = 0; prefixes[i]; i++)
            if (strncmp(p, prefixes[i], strlen(prefixes[i])) == 0)
                drop = true;
        if (!drop)
        {
            memcpy(w, p, len);
            w += len;
        }
        p += len;
    }
    *w = '\0';
    return out;
}

static int count_of(const char *trace, const char *line)
{
    int n = 0;
    for (const char *p = trace; (p = strstr(p, line)) != NULL; p += strlen(line))
        n++;
    return n;
}

static time_t at(int y, int m, int d, int h, int mi)
{
    struct tm tm = { .tm_year = y - 1900, .tm_mon = m - 1, .tm_mday = d, .tm_hour = h, .tm_min = mi, .tm_isdst = -1 };
    return mktime(&tm);
}

static void ev(apple_calendar_t *c, time_t s, time_t e, bool all_day, const char *summary)
{
    caldav_event_t *x = &c->events[c->event_count++];
    memset(x, 0, sizeof(*x));
    x->dtstart = s;
    x->dtend = e;
    x->all_day = all_day;
    snprintf(x->summary, sizeof(x->summary), "%s", summary);
}

int main(void)
{
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
    static apple_calendar_t c;
    lv_obj_t parent_obj = { 4000 };
    lv_obj_t *parent = &parent_obj;

    /* 1. no event */
    memset(&c, 0, sizeof(c));
    stub_trace_reset();
    render_events(parent, &c);
    char *old = dup_trace();
    stub_trace_reset();
    calendar_view_render(parent, c.event_count, get_item, &c);
    char *neu = dup_trace();
    compare("no event", old, neu);
    free(old);
    free(neu);

    /* 2. several days, all day, empty title, the 16 of apple_calendar */
    memset(&c, 0, sizeof(c));
    ev(&c, at(2026, 12, 7, 9, 0), at(2026, 12, 7, 10, 30), false, "Planning meeting");
    ev(&c, at(2026, 12, 7, 11, 0), at(2026, 12, 7, 12, 0), false, "");
    ev(&c, at(2026, 12, 8, 0, 0), at(2026, 12, 9, 0, 0), true, "All day");
    ev(&c, at(2026, 12, 8, 8, 5), at(2026, 12, 8, 8, 6), false, "A very long title that will be cut with dots by LVGL because it does not fit");
    ev(&c, at(2026, 12, 8, 23, 30), at(2026, 12, 9, 1, 0), false, "Over midnight");
    ev(&c, at(2026, 12, 9, 7, 0), at(2026, 12, 9, 7, 0), false, "Zero length");
    ev(&c, at(2026, 12, 24, 12, 0), at(2026, 12, 24, 13, 0), false, "Another month day");
    ev(&c, at(2027, 1, 1, 0, 0), at(2027, 1, 2, 0, 0), true, "New year");
    for (int i = 0; i < 8; i++)
        ev(&c, at(2027, 1, 5 + i, 10, 0), at(2027, 1, 5 + i, 11, 0), false, "Filler");
    stub_trace_reset();
    render_events(parent, &c);
    old = dup_trace();
    stub_trace_reset();
    calendar_view_render(parent, c.event_count, get_item, &c);
    neu = dup_trace();
    compare("16 events on 9 days", old, neu);
    printf("trace of the render: %zu bytes, %d events\n", strlen(neu), c.event_count);
    free(old);
    free(neu);

    /* 3. one event */
    c.event_count = 1;
    stub_trace_reset();
    render_events(parent, &c);
    old = dup_trace();
    stub_trace_reset();
    calendar_view_render(parent, c.event_count, get_item, &c);
    neu = dup_trace();
    compare("one event", old, neu);
    free(old);
    free(neu);

    /* 4. the box of the widget: the old draw, the new create. The 4 px border at 30 %, radius 4, right and bottom sides of the old
     * box (object 0) is the frame of widget_frame.c now (one call, widget_frame_apply(), the stub of this test records it):
     * those five calls of the old draw are the only difference. */
    stub_trace_reset();
    lv_obj_t screen = { 3999 };
    widget_apple_calendar_draw(&screen);
    old = dup_trace();
    stub_trace_reset();
    g_widget.lv_obj = NULL;
    lv_obj_t *content;
    calendar_view_create(&screen, &g_widget, &content, "Loading...");
    neu = dup_trace();
    static const char *const old_frame[] = { "style_radius(0, 4, ", "style_border_color(0, ", "style_border_opa(0, ", "style_border_width(0, 4, ",
                                             "style_border_side(0, ", NULL };
    /* the new box also says what the old border reserved: no border of the theme, 8 + 4 px of padding right and bottom */
    static const char *const new_frame[] = { "frame(0, 704, 464)\n", "style_border_width(0, 0, ", "style_pad_right(0, 12, ", "style_pad_bottom(0, 12, ", NULL };
    char *old_rest = without(old, old_frame), *new_rest = without(neu, new_frame);
    compare("box of the widget without its frame", old_rest, new_rest);
    g_checks++;
    if (count_of(old, "style_border_side(0, ") != 1 || count_of(neu, "frame(0, 704, 464)\n") != 1 ||
            count_of(neu, "style_border_width(0, 0, ") != 1 || count_of(neu, "style_border_side(0, ") != 0 ||
            count_of(neu, "style_pad_right(0, 12, ") != 1 || count_of(neu, "style_pad_bottom(0, 12, ") != 1)
    {
        g_failed++;
        printf("FAIL the box has its frame exactly once, from widget_frame_apply() (704x464)\n");
    }
    free(old_rest);
    free(new_rest);
    free(old);
    free(neu);

    /* 5. a state message is what "No upcoming events" was */
    stub_trace_reset();
    lv_obj_clean(parent);
    lv_obj_t *lbl = lv_label_create(parent);
    lv_label_set_text(lbl, "No upcoming events");
    lv_obj_set_style_text_font(lbl, &roboto_reg_18, LV_PART_MAIN | LV_STATE_DEFAULT);
    old = dup_trace();
    stub_trace_reset();
    calendar_view_message(parent, "No upcoming events");
    neu = dup_trace();
    compare("message", old, neu);
    free(old);
    free(neu);

    /* 6. 12 h: same calls as in 24 h except the text of the hours (the frozen drawing has no 12 h to compare with) */
    memset(&c, 0, sizeof(c));
    ev(&c, at(2026, 12, 7, 0, 0), at(2026, 12, 7, 0, 30), false, "Midnight");
    ev(&c, at(2026, 12, 7, 9, 5), at(2026, 12, 7, 12, 0), false, "Morning");
    ev(&c, at(2026, 12, 7, 23, 59), at(2026, 12, 8, 1, 0), false, "Late");
    stub_trace_reset();
    calendar_view_render(parent, c.event_count, get_item, &c);
    char *h24 = dup_trace();
    time_format_set_current(TIME_FORMAT_12H);
    stub_trace_reset();
    calendar_view_render(parent, c.event_count, get_item, &c);
    char *h12 = dup_trace();
    time_format_set_current(TIME_FORMAT_24H);
    g_checks++;
    if (strstr(h24, "00:00\n00:30") == NULL || strstr(h24, "23:59\n01:00") == NULL)
    {
        printf("FAIL: the 24 h hours are not in the trace\n%s\n", h24);
        g_failed++;
    }
    static const char *const want12[] = { "12:00\xC2\xA0" "AM\n12:30\xC2\xA0" "AM", "9:05\xC2\xA0" "AM\n12:00\xC2\xA0" "PM",
        "11:59\xC2\xA0" "PM\n1:00\xC2\xA0" "AM" };
    for (unsigned i = 0; i < sizeof(want12) / sizeof(want12[0]); i++)
    {
        g_checks++;
        if (strstr(h12, want12[i]) == NULL)
        {
            printf("FAIL: 12 h hours \"%s\" not in the trace\n", want12[i]);
            g_failed++;
        }
    }
    g_checks++;
    if (strstr(h12, "23:59") != NULL || strstr(h12, "\"0:") != NULL)
    {
        printf("FAIL: a 24 h hour or a 0:xx is left in the 12 h trace\n");
        g_failed++;
    }
    free(h24);
    free(h12);

    printf("calendar view: %d comparisons, %d different\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
