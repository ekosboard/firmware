#include "calendar_week_layout.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

/* See calendar_week_layout.h. Every number below is the one of the design (SPEC 8.9, elements.json of the mockups); the
 * names say what it is. The line heights are those of the fonts (checked against the real fonts by the host test). */

typedef struct {
    int head_h;                         /* header of a day */
    int wd_dy, num_dy;                  /* weekday and day number, from the top of the header */
    cal_week_font_t f_wd, f_num, f_mon, f_bar, f_time, f_title, f_more;
    int lh_num, lh_mon;                 /* line heights of the number and of the month */
    int lh_bar, lh_time, lh_title;
    int mon_gap;                        /* end of the ink of the number to the month label */
    int text_dx, title_dx;              /* the time (and "+N") and the title, from the left edge of the column */
    int title_w_off;                    /* title width = column width - this */
    int bar_inset, bar_pad_x;           /* bar from the left edge of its first column; text from the bar edge */
    int bar_h1, bar_h2;                 /* a bar of one line, of two lines */
    int bar_gap, bar_after;             /* between ranks; last rank to the first block */
    int blk_pad, blk_gap;               /* block: top and bottom pad; between blocks */
    int more_slot;                      /* height reserved for "+N" under the last block */
} cls_t;

static const cls_t CLS_L = {
    .head_h = 52, .wd_dy = 3, .num_dy = 20,
    .f_wd = CAL_FONT_B16, .f_num = CAL_FONT_B28, .f_mon = CAL_FONT_R16, .f_bar = CAL_FONT_B16,
    .f_time = CAL_FONT_B16, .f_title = CAL_FONT_R16, .f_more = CAL_FONT_B16,
    .lh_num = 32, .lh_mon = 20, .lh_bar = 20, .lh_time = 20, .lh_title = 20,
    .mon_gap = 5, .text_dx = 7, .title_dx = 8, .title_w_off = 14,
    .bar_inset = 3, .bar_pad_x = 8, .bar_h1 = 22, .bar_h2 = 40, .bar_gap = 4, .bar_after = 6,
    .blk_pad = 4, .blk_gap = 2, .more_slot = 26,
};

static const cls_t CLS_M = {
    .head_h = 44, .wd_dy = 2, .num_dy = 17,
    .f_wd = CAL_FONT_B14, .f_num = CAL_FONT_B22, .f_mon = CAL_FONT_R14, .f_bar = CAL_FONT_B14,
    .f_time = CAL_FONT_B14, .f_title = CAL_FONT_R14, .f_more = CAL_FONT_B14,
    .lh_num = 26, .lh_mon = 17, .lh_bar = 17, .lh_time = 17, .lh_title = 17,
    .mon_gap = 3, .text_dx = 7, .title_dx = 8, .title_w_off = 12,
    .bar_inset = 3, .bar_pad_x = 4, .bar_h1 = 20, .bar_h2 = 35, .bar_gap = 4, .bar_after = 6,
    .blk_pad = 4, .blk_gap = 2, .more_slot = 24,
};

#define GRID_TOP        16              /* top of the headers, and the margin on the sides (the grid is centred) */
#define GRID_BOTTOM     16              /* margin under the closing rule */
#define RULE_H          2
#define SEP_W           2
#define BODY_GAP        4               /* rule to the first bar or block */
#define COL_INSET       4               /* a frame or a hatched area starts this far from the left edge of its column */
#define COL_INSET_RIGHT 2               /* and ends this far from the right edge (width = cw - 6) */

/* ---------------------------------------------------------------------------------------------------------------
 * The week
 * ------------------------------------------------------------------------------------------------------------- */

cal_view_t calendar_week_pick_view(const char *setting, int box_w, int box_h)
{
    if (setting == NULL || strcmp(setting, "week") != 0)
        return CAL_VIEW_LIST;
    if (box_w < CAL_WEEK_BOX_M_W || box_h < CAL_WEEK_BOX_M_H)
        return CAL_VIEW_LIST;
    return (box_w >= CAL_WEEK_BOX_L_W && box_h >= CAL_WEEK_BOX_L_H) ? CAL_VIEW_WEEK_L : CAL_VIEW_WEEK_M;
}

void calendar_week_days(time_t now, time_t day[CAL_WEEK_DAYS + 1])
{
    struct tm base;
    localtime_r(&now, &base);
    base.tm_mday -= (base.tm_wday + 6) % 7;                     /* back to Monday */
    base.tm_hour = base.tm_min = base.tm_sec = 0;
    for (int i = 0; i <= CAL_WEEK_DAYS; i++)
    {
        struct tm t = base;
        t.tm_mday += i;                                         /* mktime() normalises the day of the month */
        t.tm_isdst = -1;                                        /* and finds the offset of THAT midnight: a week is 167, 168 or 169 h */
        day[i] = mktime(&t);
    }
}

/* Index of the day `t` falls in: -1 before the week, CAL_WEEK_DAYS from the next Monday on. */
static int day_index(const time_t day[CAL_WEEK_DAYS + 1], int64_t t)
{
    if (t < (int64_t)day[0])
        return -1;
    for (int i = 0; i < CAL_WEEK_DAYS; i++)
        if (t < (int64_t)day[i + 1])
            return i;
    return CAL_WEEK_DAYS;
}

const char *calendar_week_el_text(const cal_week_el_t *el)
{
    return el->text != NULL ? el->text : el->small;
}

void calendar_week_message_pos(cal_view_t view, bool under_rule, int *x, int *y)
{
    const cls_t *c = view == CAL_VIEW_WEEK_L ? &CLS_L : &CLS_M;
    if (under_rule)
    {
        *x = 24;                                    /* the first glyph of the text starts here (the label is moved back by its bearing) */
        *y = GRID_TOP + c->head_h + RULE_H + 3;
    }
    else
    {
        *x = 16;
        *y = 11;
    }
}

/* ---------------------------------------------------------------------------------------------------------------
 * The layout
 * ------------------------------------------------------------------------------------------------------------- */

typedef struct {
    cal_week_el_t *out;
    int            max, n;
    bool           overflow;
} sink_t;

static cal_week_el_t *add(sink_t *s, cal_el_kind_t kind, int x, int y, int w, int h)
{
    if (s->n >= s->max)
    {
        s->overflow = true;
        return NULL;
    }
    cal_week_el_t *e = &s->out[s->n++];
    memset(e, 0, sizeof(*e));
    e->kind = (uint8_t)kind;
    e->x = (int16_t)x;
    e->y = (int16_t)y;
    e->w = (int16_t)w;
    e->h = (int16_t)h;
    return e;
}

static void add_label(sink_t *s, int x, int y, int w, int h, cal_week_font_t font, bool white, int lines, const char *text,
        const char *small)
{
    cal_week_el_t *e = add(s, CAL_EL_LABEL, x, y, w, h);
    if (e == NULL)
        return;
    e->font = (uint8_t)font;
    e->white = white;
    e->lines = (uint8_t)lines;
    if (text != NULL)
        e->text = text;
    else
        snprintf(e->small, sizeof(e->small), "%s", small);
}

static const char *title_of(const cal_week_event_t *ev)
{
    return (ev->summary != NULL && ev->summary[0] != '\0') ? ev->summary : "(untitled)";
}

typedef struct {
    int8_t first, last;                 /* columns */
    int8_t rank;                        /* -1: none left */
    int8_t lines;
    uint8_t idx;                        /* the event */
} bar_t;

/* The work tables of calendar_week_layout(): 64 bars and 7 x 64 event indices. They are taken from the heap, not from the stack:
 * the function runs on the 4 KB stack of widget_manager_task (a PUT of the widget), where 2.3 KB of locals overflowed it. */
typedef struct {
    bar_t   bars[CAL_WEEK_MAX_IN];
    uint8_t col_ev[CAL_WEEK_DAYS][CAL_WEEK_MAX_IN];
} scratch_t;

static bool bar_before(const bar_t *a, const bar_t *b)
{
    if (a->first != b->first)
        return a->first < b->first;
    const int la = a->last - a->first, lb = b->last - b->first;
    if (la != lb)
        return la > lb;                 /* the longest first */
    return a->idx < b->idx;
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

int calendar_week_layout(const cal_week_input_t *in, cal_week_el_t *out, int max_out, cal_week_stats_t *stats)
{
    cal_week_stats_t local;
    cal_week_stats_t *st = stats != NULL ? stats : &local;
    memset(st, 0, sizeof(*st));
    st->capped_col = -1;
    st->today_col = -1;

    const cal_view_t view = (in->box_w >= CAL_WEEK_BOX_L_W && in->box_h >= CAL_WEEK_BOX_L_H) ? CAL_VIEW_WEEK_L : CAL_VIEW_WEEK_M;
    const cls_t *c = view == CAL_VIEW_WEEK_L ? &CLS_L : &CLS_M;
    sink_t sink = { out, max_out, 0, false };

    const int cw = (in->box_w - 2 * GRID_TOP) / CAL_WEEK_DAYS;
    const int gx = (in->box_w - CAL_WEEK_DAYS * cw) / 2;                /* the grid is centred */
    const int head_rule_y = GRID_TOP + c->head_h;
    const int foot_y = in->box_h - GRID_BOTTOM - RULE_H;
    const int limit = foot_y - BODY_GAP;                                /* a block ends above this */
    const int y0 = head_rule_y + RULE_H + BODY_GAP;                     /* first bar, or first block with no bar */
    st->cw = cw;
    st->limit_y = limit;

    calendar_week_days(in->now, st->day);
    for (int i = 0; i < CAL_WEEK_DAYS; i++)
        if ((int64_t)in->now >= (int64_t)st->day[i] && (int64_t)in->now < (int64_t)st->day[i + 1])
            st->today_col = i;

    const int n_in = in->count < CAL_WEEK_MAX_IN ? in->count : CAL_WEEK_MAX_IN;

    /* ---- which events are bars, which are blocks, which are outside the week ---- */
    scratch_t *scratch = malloc(sizeof(*scratch));
    if (scratch == NULL)
    {
        st->overflow = true;                                        /* nothing could be placed */
        return 0;
    }
    bar_t *bars = scratch->bars;
    uint8_t (*col_ev)[CAL_WEEK_MAX_IN] = scratch->col_ev;
    int nbars = 0;
    uint8_t col_n[CAL_WEEK_DAYS] = { 0 };
    for (int i = 0; i < n_in; i++)
    {
        cal_week_event_t ev;
        in->get(in->ctx, i, &ev);
        const bool is_bar = ev.all_day || (ev.end - ev.start) >= 86400;
        if (is_bar)
        {
            const int64_t last_t = ev.end > ev.start ? ev.end - 1 : ev.start;      /* end of an all-day event is the next midnight */
            const int first = day_index(st->day, ev.start);
            const int last = day_index(st->day, last_t);
            if (last < 0 || first >= CAL_WEEK_DAYS)
            {
                st->skipped++;
                continue;
            }
            bars[nbars].first = (int8_t)clampi(first, 0, CAL_WEEK_DAYS - 1);
            bars[nbars].last = (int8_t)clampi(last, 0, CAL_WEEK_DAYS - 1);
            bars[nbars].idx = (uint8_t)i;
            bars[nbars].rank = -1;
            bars[nbars].lines = 1;
            nbars++;
        }
        else
        {
            const int col = day_index(st->day, ev.start);
            if (col < 0 || col >= CAL_WEEK_DAYS)
            {
                st->skipped++;                  /* began before Monday (22:00 on Sunday, still on): the day of its start is not here */
                continue;
            }
            col_ev[col][col_n[col]++] = (uint8_t)i;
        }
    }

    /* ---- the cap of the reader ---- */
    int cap_extra = 0;
    if (in->in_window > in->count && in->count > 0)
    {
        cal_week_event_t last;
        in->get(in->ctx, n_in - 1, &last);
        st->capped_col = clampi(day_index(st->day, last.start), 0, CAL_WEEK_DAYS - 1);
        cap_extra = in->in_window - in->count;
    }

    int total_timed = 0;
    for (int d = 0; d < CAL_WEEK_DAYS; d++)
        total_timed += col_n[d];
    st->state = (nbars == 0 && total_timed == 0 && st->capped_col < 0) ? CAL_WEEK_EMPTY : CAL_WEEK_GRID;

    /* ---- frame: rules, separators ---- */
    const int grid_w = cw * CAL_WEEK_DAYS;
    if (st->state == CAL_WEEK_GRID)
        for (int d = 1; d < CAL_WEEK_DAYS; d++)
            add(&sink, CAL_EL_RECT, gx + d * cw, GRID_TOP, SEP_W, foot_y + RULE_H - GRID_TOP);
    add(&sink, CAL_EL_RECT, gx, head_rule_y, grid_w, RULE_H);
    if (st->state == CAL_WEEK_GRID)
        add(&sink, CAL_EL_RECT, gx, foot_y, grid_w, RULE_H);

    /* ---- headers ---- */
    for (int d = 0; d < CAL_WEEK_DAYS; d++)
    {
        const int x = gx + d * cw;
        const bool today = d == st->today_col;
        struct tm tm;
        const time_t noon = st->day[d] + 12 * 3600;                 /* a time of that day whatever the offset of its midnight */
        localtime_r(&noon, &tm);
        char wd[8], mon[8], num[8];
        strftime(wd, sizeof(wd), "%a", &tm);
        if (wd[0] >= 'a' && wd[0] <= 'z')
            wd[0] = (char)(wd[0] - 32);                             /* newlib may give it in lower case */
        strftime(mon, sizeof(mon), "%b", &tm);
        if (mon[0] >= 'a' && mon[0] <= 'z')
            mon[0] = (char)(mon[0] - 32);
        snprintf(num, sizeof(num), "%d", tm.tm_mday);

        if (today)
            add(&sink, CAL_EL_RECT, x, GRID_TOP, cw, c->head_h);
        add_label(&sink, x + c->text_dx, GRID_TOP + c->wd_dy, cw - 2 * c->text_dx, c->lh_time,
                c->f_wd, today, 1, NULL, wd);
        const int num_y = GRID_TOP + c->num_dy;
        add_label(&sink, x + c->text_dx, num_y, cw - 2 * c->text_dx, c->lh_num, c->f_num, today, 1, NULL, num);
        if (d == 0 || tm.tm_mday == 1)
        {
            const int nw = in->measure.ink_right(in->measure.ctx, c->f_num, num);
            const int mx = x + c->text_dx + nw + c->mon_gap;
            add_label(&sink, mx, num_y + c->lh_num - c->lh_mon - 2, x + cw - 2 - mx, c->lh_mon, c->f_mon, today, 1, NULL, mon);
        }
        st->lines_total += 2 + (d == 0 || tm.tm_mday == 1);
    }

    if (st->state == CAL_WEEK_EMPTY)
    {
        st->body_y = y0;
        free(scratch);
        return sink.n;
    }

    /* ---- bars: ranks in the order of the start, the longest first ---- */
    for (int i = 1; i < nbars; i++)                                 /* insertion sort: 32 bars at most, stable */
    {
        const bar_t b = bars[i];
        int j = i - 1;
        while (j >= 0 && bar_before(&b, &bars[j]))
        {
            bars[j + 1] = bars[j];
            j--;
        }
        bars[j + 1] = b;
    }
    bool used[CAL_WEEK_RANKS][CAL_WEEK_DAYS] = { { false } };
    int rank_h[CAL_WEEK_RANKS] = { 0, 0 };
    uint8_t hidden_bars[CAL_WEEK_DAYS] = { 0 };
    for (int k = 0; k < nbars; k++)
    {
        bar_t *b = &bars[k];
        for (int r = 0; r < CAL_WEEK_RANKS && b->rank < 0; r++)
        {
            bool free = true;
            for (int d = b->first; d <= b->last; d++)
                free = free && !used[r][d];
            if (free)
            {
                b->rank = r;
                for (int d = b->first; d <= b->last; d++)
                    used[r][d] = true;
            }
        }
        if (b->rank < 0)
        {
            st->bars_hidden++;
            for (int d = b->first; d <= b->last; d++)
                hidden_bars[d]++;
            continue;
        }
        st->bars_ranked++;
        cal_week_event_t ev;
        in->get(in->ctx, b->idx, &ev);
        const int text_w = (b->last - b->first + 1) * cw - 6 - 2 * c->bar_pad_x;
        b->lines = in->measure.lines(in->measure.ctx, c->f_bar, title_of(&ev), text_w);
        if (b->lines > 2)
            b->lines = 2;
        const int h = b->lines == 1 ? c->bar_h1 : c->bar_h2;
        if (h > rank_h[b->rank])
            rank_h[b->rank] = h;
    }
    int body_y = y0;
    int rank_y[CAL_WEEK_RANKS] = { y0, y0 };
    if (rank_h[0] > 0)
    {
        st->ranks = rank_h[1] > 0 ? 2 : 1;
        rank_y[1] = y0 + rank_h[0] + c->bar_gap;
        body_y = (st->ranks == 2 ? rank_y[1] + rank_h[1] : y0 + rank_h[0]) + c->bar_after;
    }
    st->body_y = body_y;
    for (int k = 0; k < nbars; k++)
    {
        const bar_t *b = &bars[k];
        if (b->rank < 0)
            continue;
        cal_week_event_t ev;
        in->get(in->ctx, b->idx, &ev);
        const int bx = gx + b->first * cw + c->bar_inset;
        const int bw = (b->last - b->first + 1) * cw - 6;
        const int bh = rank_h[b->rank];
        add(&sink, CAL_EL_RECT, bx, rank_y[b->rank], bw, bh);
        const int th = b->lines * c->lh_bar;
        add_label(&sink, bx + c->bar_pad_x, rank_y[b->rank] + (bh - th + 1) / 2, bw - 2 * c->bar_pad_x, th, c->f_bar, true,
                b->lines, title_of(&ev), NULL);
        st->lines_total += b->lines;
    }

    /* ---- the blocks of each column ---- */
    const int title_w = cw - c->title_w_off;
    for (int d = 0; d < CAL_WEEK_DAYS; d++)
    {
        const int x = gx + d * cw;
        const int n = col_n[d];
        st->timed[d] = n;
        uint8_t n2[CAL_WEEK_MAX_IN];                                /* lines each title needs, two at most */
        for (int k = 0; k < n; k++)
        {
            cal_week_event_t ev;
            in->get(in->ctx, col_ev[d][k], &ev);
            const int l = in->measure.lines(in->measure.ctx, c->f_title, title_of(&ev), title_w);
            n2[k] = (uint8_t)(l > 2 ? 2 : (l < 1 ? 1 : l));
        }
        const int extra = hidden_bars[d] + (d == st->capped_col ? cap_extra : 0);     /* what a "+N" has to say besides */
        const int blk1 = c->blk_pad + c->lh_time + c->lh_title + c->blk_pad;

        /* first try: two-line titles; the "+N" slot is needed only when something is counted in it */
        int cursor = body_y;
        bool all_fit = true;
        for (int k = 0; k < n && all_fit; k++)
        {
            const int h = blk1 + (n2[k] - 1) * c->lh_title;
            if (cursor + h > limit)
                all_fit = false;
            else
                cursor += h + c->blk_gap;
        }
        bool one_line = false;
        int placed = n;
        if (!all_fit || (extra > 0 && cursor + c->more_slot > limit))
        {
            /* second try: one-line titles, as many blocks as fit, the last whole slot given to "+N" */
            one_line = true;
            for (int k = 0; k < n; k++)
                n2[k] = 1;
            placed = 0;
            cursor = body_y;
            while (placed < n && cursor + blk1 <= limit)
            {
                cursor += blk1 + c->blk_gap;
                placed++;
            }
            if (placed < n || extra > 0)
            {
                while (placed > 0 && cursor + c->more_slot > limit)
                {
                    cursor -= blk1 + c->blk_gap;
                    placed--;
                }
            }
        }
        st->one_line[d] = one_line;
        st->placed[d] = placed;
        const int more = (n - placed) + extra;
        st->more[d] = more;

        cursor = body_y;
        for (int k = 0; k < placed; k++)
        {
            cal_week_event_t ev;
            in->get(in->ctx, col_ev[d][k], &ev);
            const int h = blk1 + (n2[k] - 1) * c->lh_title;
            if (d == st->today_col && ev.start <= (int64_t)in->now && (int64_t)in->now < ev.end)
                add(&sink, CAL_EL_FRAME, x + COL_INSET, cursor, cw - COL_INSET - COL_INSET_RIGHT, h);
            struct tm tm;
            const time_t t = (time_t)ev.start;
            localtime_r(&t, &tm);
            char hhmm[TIME_FORMAT_BUF];
            time_format_hm(hhmm, sizeof(hhmm), tm.tm_hour, tm.tm_min, in->fmt);
            /* 12 h: "10:30 PM" is wider than a narrow column: the compact form ("10:30p") then, never a cut label */
            if (in->fmt == TIME_FORMAT_12H && in->measure.ink_right != NULL &&
                    in->measure.ink_right(in->measure.ctx, c->f_time, hhmm) > cw - 2 * c->text_dx)
                time_format_hm_compact(hhmm, sizeof(hhmm), tm.tm_hour, tm.tm_min, in->fmt);
            add_label(&sink, x + c->text_dx, cursor + c->blk_pad, cw - 2 * c->text_dx, c->lh_time, c->f_time, false, 1, NULL, hhmm);
            add_label(&sink, x + c->title_dx, cursor + c->blk_pad + c->lh_time, title_w, n2[k] * c->lh_title, c->f_title, false,
                    n2[k], title_of(&ev), NULL);
            st->lines_total += 1 + n2[k];
            cursor += h + c->blk_gap;
        }
        if (more > 0)
        {
            char s[CAL_WEEK_SMALL];
            snprintf(s, sizeof(s), "+%d", more);
            add_label(&sink, x + c->text_dx, cursor + c->blk_pad, cw - 2 * c->text_dx, c->lh_time, c->f_more, false, 1, NULL, s);
            st->lines_total++;
        }
    }

    /* ---- the days the reader did not reach ---- */
    if (st->capped_col >= 0)
        for (int d = st->capped_col + 1; d < CAL_WEEK_DAYS; d++)
            add(&sink, CAL_EL_HATCH, gx + d * cw + COL_INSET, head_rule_y + RULE_H + 2, cw - COL_INSET - COL_INSET_RIGHT,
                    limit - (head_rule_y + RULE_H + 2));

    st->overflow = sink.overflow;
    free(scratch);
    return sink.n;
}
