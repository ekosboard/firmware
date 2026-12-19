#ifndef CALENDAR_WEEK_LAYOUT_H
#define CALENDAR_WEEK_LAYOUT_H

/* The week view of the calendar widgets (grid A of the design: seven columns, one agenda per day), the part that decides
 * WHERE everything goes. Pure C: no LVGL, no ESP-IDF, no allocation. It takes the events of the week and the size of the
 * box and returns a list of rectangles and labels with their position, size and font; calendar_week.c turns that list into
 * LVGL objects and tests/host checks it. The text is measured by two callbacks of the caller (the real LVGL on the board
 * and on the host, a fixed-width fake in the logic tests), so that this file never disagrees with what LVGL draws.
 *
 * What it implements is the rules of SPEC 8.9 and NOTE-CALENDRIER-SEMAINE.md section 3:
 *   - the week is [Monday 00:00, next Monday 00:00) in local time; every midnight comes from mktime(), never "+ 86400";
 *   - an all-day event or one of 24 h and more is a BAR over the columns of its days (clipped to the week), at most two
 *     ranks, filled in the order of the start, the longest first; a bar with no rank is counted in the "+N" of each day it
 *     covers; any other event is a BLOCK (start time, then title) in the column of its start day;
 *   - a title has two lines at most; when the blocks of a column do not fit with two-line titles, that column goes to
 *     one-line titles; when some are left, the last whole slot becomes "+N";
 *   - today is a black header, the event on now has a 2 px frame;
 *   - when the reader stopped at its cap (in_window > events read), the days after the day of the last event read are
 *     hatched and the column of that day gets "+N" for what was not read: a day is never shown empty without being read. */

#include <stdbool.h>
#include "time_format.h"
#include <stdint.h>
#include <time.h>

#define CAL_WEEK_DAYS       7
#define CAL_WEEK_RANKS      2
#define CAL_WEEK_MAX_IN     64              /* events taken from the caller: the calendar widgets keep 32 at most */
#define CAL_WEEK_MAX_EL     224             /* elements of one grid: 32 events -> 64 labels, headers 28, bars, frames, ... */
#define CAL_WEEK_SMALL      16

#define CAL_WEEK_BOX_M_W    480             /* smallest box of the week view */
#define CAL_WEEK_BOX_M_H    320
#define CAL_WEEK_BOX_L_W    704             /* from this size on: the L class (bigger fonts) */
#define CAL_WEEK_BOX_L_H    464

typedef enum {
    CAL_VIEW_LIST = 0,                      /* the list of events (calendar_view.c), as it always was */
    CAL_VIEW_WEEK_M,                        /* 480 x 320 and more: fonts 14 / 22 */
    CAL_VIEW_WEEK_L,                        /* 704 x 464 and more: fonts 16 / 28 */
} cal_view_t;

typedef enum {
    CAL_FONT_B14, CAL_FONT_B16, CAL_FONT_B22, CAL_FONT_B28,
    CAL_FONT_R14, CAL_FONT_R16, CAL_FONT_R22,
    CAL_FONT_COUNT,
} cal_week_font_t;

typedef enum {
    CAL_EL_RECT,                            /* filled black rectangle */
    CAL_EL_FRAME,                           /* 2 px black frame, transparent inside (the event on now) */
    CAL_EL_HATCH,                           /* the area of a day that was not read: 2 px frame + vertical bars 2 px every 4 px */
    CAL_EL_LABEL,                           /* text, left aligned, in a box of fixed size */
} cal_el_kind_t;

typedef struct {
    uint8_t     kind;                       /* cal_el_kind_t */
    uint8_t     font;                       /* cal_week_font_t, labels only */
    bool        white;                      /* label: white text (on a black rectangle) */
    uint8_t     lines;                      /* label: 1 or 2 lines (a title ends in "..." when it does not fit) */
    int16_t     x, y, w, h;                 /* relative to the top left corner of the box */
    const char *text;                       /* the title (valid during the render), or NULL: `small` */
    char        small[CAL_WEEK_SMALL];      /* "Mon", "30", "08:30", "+4" */
} cal_week_el_t;

/* An event as the layout needs it. `summary` may be NULL or empty ("(untitled)"). */
typedef struct {
    int64_t     start;                      /* UTC seconds */
    int64_t     end;
    bool        all_day;
    const char *summary;
} cal_week_event_t;

typedef void (*cal_week_event_fn)(const void *ctx, int index, cal_week_event_t *out);

typedef struct {
    /* Number of lines `text` needs in a box of `width` px with this font (1, 2, ... as LVGL breaks it). */
    int (*lines)(void *ctx, cal_week_font_t font, const char *text, int width);
    /* Where the ink of `text` ends on one line, from the origin of its label (the design puts the month after the INK of the
     * day number, which is not its advance: "1" ends at 11 px, "30" at 31). */
    int (*ink_right)(void *ctx, cal_week_font_t font, const char *text);
    void *ctx;
} cal_week_measure_t;

typedef struct {
    int                 box_w, box_h;
    time_t              now;
    int                 count;              /* events given, sorted by start */
    cal_week_event_fn   get;
    const void         *ctx;
    int                 in_window;          /* occurrences the reader found in the week before its cut: > count when it stopped at
                                             * its cap; 0 or <= count: nothing was cut */
    cal_week_measure_t  measure;
    time_format_t       fmt;                /* how the time of a block is written; 0 = TIME_FORMAT_24H, what a caller that
                                             * does not know about the setting gets */
} cal_week_input_t;

typedef enum {
    CAL_WEEK_GRID = 0,                      /* columns and blocks */
    CAL_WEEK_EMPTY,                         /* nothing on this week: the headers and the rule only; the caller writes the message */
} cal_week_state_t;

typedef struct {
    cal_week_state_t state;
    time_t      day[CAL_WEEK_DAYS + 1];     /* the seven local midnights and the next Monday's */
    int         today_col;                  /* -1: today is not in this week (the box was drawn with an old clock) */
    int         cw;                         /* column width */
    int         body_y;                     /* y of the first block */
    int         limit_y;                    /* bottom the blocks must stay above */
    int         bars_ranked, bars_hidden;   /* bars drawn, bars with no rank */
    int         ranks;                      /* ranks used: 0, 1 or 2 */
    int         placed[CAL_WEEK_DAYS];      /* blocks drawn in the column */
    int         timed[CAL_WEEK_DAYS];       /* events of the column that are blocks */
    int         more[CAL_WEEK_DAYS];        /* the N of the "+N" of the column, 0: none */
    bool        one_line[CAL_WEEK_DAYS];    /* the column went to one-line titles */
    int         capped_col;                 /* column of the last event read when the cap was reached, else -1 */
    int         skipped;                    /* events outside the week (a timed one that began before Monday) */
    bool        overflow;                   /* the element table was too small (never with CAL_WEEK_MAX_IN events) */
    int         lines_total;                /* all text lines drawn: a measure of the work */
} cal_week_stats_t;

#ifdef __cplusplus
extern "C" {
#endif

    /* The view to draw: CAL_VIEW_WEEK_L or _M only for `setting` "week" (exactly) and a box of at least 480 x 320;
     * anything else, a smaller box included, is the list. */
    cal_view_t calendar_week_pick_view(const char *setting, int box_w, int box_h);

    /* The seven local midnights of the week of `now` (Monday first) and the next Monday's. */
    void calendar_week_days(time_t now, time_t day[CAL_WEEK_DAYS + 1]);

    /* Lays the week out. Returns the number of elements written to out (at most max_out; stats->overflow says if there
     * was not room). `stats` may be NULL. A grid with no event of the week gives CAL_WEEK_EMPTY and only the headers. */
    int calendar_week_layout(const cal_week_input_t *in, cal_week_el_t *out, int max_out, cal_week_stats_t *stats);

    /* The text of an element (its title, or its small buffer). */
    const char *calendar_week_el_text(const cal_week_el_t *el);

    /* Where the message of an empty week or a state goes (SPEC: top left, Regular 22). x is where the INK of the first glyph starts
     * (the label is placed that far back: the design aligns the text on its ink), y the top of the label. For the empty week, under the rule. */
    void calendar_week_message_pos(cal_view_t view, bool under_rule, int *x, int *y);

#ifdef __cplusplus
}
#endif

#endif
