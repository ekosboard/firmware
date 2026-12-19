/* Host test of calendar_week_layout.c: the placement rules of the week view (SPEC 8.9), with a fake text measure (fixed width per
 * font, wrapping on characters) so that the logic is tested alone; the real fonts are in render-calendar-week/. Built by
 * run-week-layout.sh, under ASan and UBSan. TZ is Europe/Brussels: the DST weeks are in it. */
#include "calendar_week_layout.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failed;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- the fake measure: 7 px per character at 14, 8 at 16, 11 at 22, 15 at 28 ---- */
static int cpx(cal_week_font_t f)
{
    switch (f) { case CAL_FONT_B14: case CAL_FONT_R14: return 7; case CAL_FONT_B16: case CAL_FONT_R16: return 8;
        case CAL_FONT_B22: case CAL_FONT_R22: return 11; default: return 15; }
}
static int fake_lines(void *ctx, cal_week_font_t f, const char *t, int w)
{
    (void)ctx;
    const int per = w / cpx(f);
    const int n = (int)strlen(t);
    return per <= 0 ? 1 : (n + per - 1) / per < 1 ? 1 : (n + per - 1) / per;
}
static int fake_width(void *ctx, cal_week_font_t f, const char *t) { (void)ctx; return (int)strlen(t) * cpx(f) - 1; }

/* ---- events ---- */
typedef struct { cal_week_event_t ev[CAL_WEEK_MAX_IN]; int n; } evs_t;
static void get(const void *ctx, int i, cal_week_event_t *out) { *out = ((const evs_t *)ctx)->ev[i]; }

static int64_t at(int y, int mo, int d, int h, int mi)
{
    struct tm t = { .tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_hour = h, .tm_min = mi, .tm_isdst = -1 };
    return (int64_t)mktime(&t);
}
static void timed(evs_t *e, int64_t start, int minutes, const char *title)
{
    e->ev[e->n++] = (cal_week_event_t){ start, start + minutes * 60, false, title };
}
static void allday(evs_t *e, int y, int mo, int d, int days, const char *title)     /* from the day d, `days` days long */
{
    e->ev[e->n++] = (cal_week_event_t){ at(y, mo, d, 0, 0), at(y, mo, d + days, 0, 0), true, title };
}
static void sort(evs_t *e)
{
    for (int i = 1; i < e->n; i++)
    {
        cal_week_event_t x = e->ev[i];
        int j = i - 1;
        while (j >= 0 && e->ev[j].start > x.start) { e->ev[j + 1] = e->ev[j]; j--; }
        e->ev[j + 1] = x;
    }
}

static cal_week_el_t g_el[CAL_WEEK_MAX_EL];
static cal_week_stats_t g_st;
static int g_n;

static time_format_t g_fmt = TIME_FORMAT_24H;       /* the format of the next run: 24 h unless a test says otherwise */

static void run(const evs_t *e, int w, int h, int64_t now, int in_window)
{
    const cal_week_input_t in = { w, h, (time_t)now, e->n, get, e, in_window, { fake_lines, fake_width, NULL }, g_fmt };
    g_n = calendar_week_layout(&in, g_el, CAL_WEEK_MAX_EL, &g_st);
}

static const cal_week_el_t *find_label(const char *text)
{
    for (int i = 0; i < g_n; i++)
        if (g_el[i].kind == CAL_EL_LABEL && strcmp(calendar_week_el_text(&g_el[i]), text) == 0)
            return &g_el[i];
    return NULL;
}
static int count_kind(int kind)
{
    int n = 0;
    for (int i = 0; i < g_n; i++)
        n += g_el[i].kind == kind;
    return n;
}

/* 12 h: the time of a block is "6:00 PM" (no-break space), the compact "6:00p" when the column is too narrow for it */
static void test_12h(void)
{
    static const char NBSP_PM[] = "6:00\xC2\xA0" "PM";
    evs_t e = { .n = 0 };
    timed(&e, at(2026, 12, 1, 18, 0), 60, "Dinner");
    timed(&e, at(2026, 12, 2, 0, 0), 30, "Midnight");
    timed(&e, at(2026, 12, 3, 12, 5), 30, "Noon");
    sort(&e);
    const int64_t now = at(2026, 12, 1, 9, 0);

    g_fmt = TIME_FORMAT_24H;
    run(&e, 704, 464, now, 0);
    CHECK(find_label("18:00") != NULL && find_label("00:00") != NULL && find_label("12:05") != NULL);

    g_fmt = TIME_FORMAT_12H;
    run(&e, 704, 464, now, 0);                      /* L: column 96, text 82 px; "6:00 PM" = 9 bytes x 8 - 1 = 71 */
    CHECK(find_label(NBSP_PM) != NULL);
    CHECK(find_label("12:00\xC2\xA0" "AM") != NULL);   /* midnight, never 0:00 */
    CHECK(find_label("12:05\xC2\xA0" "PM") != NULL);   /* noon */
    CHECK(find_label("18:00") == NULL && find_label("0:00") == NULL);

    run(&e, 480, 320, now, 0);                      /* M at its smallest: column 64, text 50 px: "6:00 PM" = 62 does not fit */
    CHECK(find_label(NBSP_PM) == NULL);
    CHECK(find_label("6:00p") != NULL);
    CHECK(find_label("12:00a") != NULL && find_label("12:05p") != NULL);
    CHECK(g_st.state == CAL_WEEK_GRID);

    g_fmt = TIME_FORMAT_24H;
}

int main(void)
{
    setenv("TZ", "Europe/Brussels", 1);
    tzset();
    test_12h();

    /* ---- the view picked ---- */
    CHECK(calendar_week_pick_view("week", 704, 464) == CAL_VIEW_WEEK_L);
    CHECK(calendar_week_pick_view("week", 780, 464) == CAL_VIEW_WEEK_L);
    CHECK(calendar_week_pick_view("week", 704, 463) == CAL_VIEW_WEEK_M);
    CHECK(calendar_week_pick_view("week", 703, 464) == CAL_VIEW_WEEK_M);
    CHECK(calendar_week_pick_view("week", 480, 320) == CAL_VIEW_WEEK_M);
    CHECK(calendar_week_pick_view("week", 479, 320) == CAL_VIEW_LIST);
    CHECK(calendar_week_pick_view("week", 480, 319) == CAL_VIEW_LIST);
    CHECK(calendar_week_pick_view("week", 320, 200) == CAL_VIEW_LIST);          /* S keeps the list */
    CHECK(calendar_week_pick_view("list", 704, 464) == CAL_VIEW_LIST);
    CHECK(calendar_week_pick_view(NULL, 704, 464) == CAL_VIEW_LIST);
    CHECK(calendar_week_pick_view("", 704, 464) == CAL_VIEW_LIST);
    CHECK(calendar_week_pick_view("Week", 704, 464) == CAL_VIEW_LIST);          /* an unknown value falls back on the list */
    CHECK(calendar_week_pick_view("weekly", 704, 464) == CAL_VIEW_LIST);

    /* ---- the week and the changes of hour ---- */
    time_t day[CAL_WEEK_DAYS + 1];
    calendar_week_days((time_t)at(2026, 12, 3, 10, 0), day);                     /* Thursday 3 December 2026 */
    CHECK((int64_t)day[0] == at(2026, 11, 30, 0, 0));
    for (int i = 0; i <= 7; i++)
        CHECK((int64_t)day[i] == at(2026, 11, 30 + i, 0, 0));
    CHECK((int64_t)day[7] - (int64_t)day[0] == 7 * 86400);
    calendar_week_days((time_t)at(2026, 12, 6, 23, 59), day);                    /* Sunday evening: the same week */
    CHECK((int64_t)day[0] == at(2026, 11, 30, 0, 0));
    calendar_week_days((time_t)at(2026, 11, 30, 0, 0), day);                     /* Monday 00:00 sharp */
    CHECK((int64_t)day[0] == at(2026, 11, 30, 0, 0));
    calendar_week_days((time_t)at(2026, 10, 28, 12, 0), day);                    /* the week of the end of DST: Mon 26 Oct, Sun 25 was before */
    CHECK((int64_t)day[7] - (int64_t)day[0] == 7 * 86400);
    calendar_week_days((time_t)at(2026, 10, 22, 12, 0), day);                    /* Mon 19 to Mon 26 October: contains Sunday 25 October, 25 h */
    CHECK((int64_t)day[7] - (int64_t)day[0] == 7 * 86400 + 3600);
    CHECK((int64_t)day[7] - (int64_t)day[6] == 86400 + 3600);                    /* Sunday is 25 h long: + 86400 would be wrong */
    CHECK((int64_t)day[7] == at(2026, 10, 26, 0, 0));
    calendar_week_days((time_t)at(2026, 3, 26, 12, 0), day);                     /* Mon 23 to Mon 30 March: Sunday 29 is 23 h */
    CHECK((int64_t)day[7] - (int64_t)day[0] == 7 * 86400 - 3600);
    CHECK((int64_t)day[7] == at(2026, 3, 30, 0, 0));
    for (int i = 0; i < 7; i++)
    {
        struct tm t;
        time_t m = day[i];
        localtime_r(&m, &t);
        CHECK(t.tm_hour == 0 && t.tm_min == 0 && t.tm_wday == (i + 1) % 7);
    }

    /* ---- the typical week, L: the mockup calendar_week_l ---- */
    evs_t e = { .n = 0 };
    const int64_t NOW = at(2026, 12, 3, 10, 0);
    timed(&e, at(2026, 11, 30, 8, 30), 45, "School run");
    timed(&e, at(2026, 11, 30, 18, 30), 60, "Gym");
    timed(&e, at(2026, 12, 2, 14, 0), 30, "Call with Paul");
    timed(&e, at(2026, 12, 3, 9, 30), 90, "Team meeting");
    timed(&e, at(2026, 12, 3, 12, 30), 60, "Lunch with Marie and Paul");
    timed(&e, at(2026, 12, 3, 18, 0), 60, "Piano lesson");
    timed(&e, at(2026, 12, 4, 14, 0), 45, "Dentist");
    timed(&e, at(2026, 12, 4, 19, 30), 120, "Dinner at Paul and Marie");
    timed(&e, at(2026, 12, 5, 10, 0), 120, "Market");
    timed(&e, at(2026, 12, 5, 15, 0), 90, "Football match");
    timed(&e, at(2026, 12, 6, 11, 0), 90, "Family brunch");
    allday(&e, 2026, 12, 2, 3, "Conference in Lyon");                            /* Wed 2 to Fri 4 */
    allday(&e, 2026, 12, 4, 1, "Marie's birthday");
    sort(&e);
    run(&e, 704, 464, NOW, 0);
    CHECK(g_st.state == CAL_WEEK_GRID && g_st.cw == 96 && !g_st.overflow);
    CHECK(g_st.today_col == 3);
    CHECK(g_st.bars_ranked == 2 && g_st.bars_hidden == 0 && g_st.ranks == 2);
    CHECK(g_st.body_y == 146 && g_st.limit_y == 442);                            /* two ranks: 74 + 22 + 4 + 40 + 6 */
    CHECK(count_kind(CAL_EL_RECT) == 6 + 2 + 1 + 2);                             /* separators, rules, today, bars */
    CHECK(count_kind(CAL_EL_FRAME) == 1 && count_kind(CAL_EL_HATCH) == 0);
    {
        int placed = 0;
        for (int d = 0; d < 7; d++) placed += g_st.placed[d];
        CHECK(placed == 11);
        CHECK(g_st.placed[0] == 2 && g_st.placed[1] == 0 && g_st.placed[2] == 1 && g_st.placed[3] == 3 && g_st.placed[4] == 2);
        for (int d = 0; d < 7; d++) CHECK(g_st.more[d] == 0 && !g_st.one_line[d]);
    }
    const cal_week_el_t *l;
    CHECK((l = find_label("Conference in Lyon")) != NULL && l->x == 219 && l->y == 75 && l->w == 266 && l->h == 20 && l->lines == 1 && l->white);
    CHECK((l = find_label("Marie's birthday")) != NULL && l->x == 411 && l->y == 100 && l->w == 74 && l->h == 40 && l->lines == 2 && l->white);
    CHECK((l = find_label("08:30")) != NULL && l->x == 23 && l->y == 150 && l->h == 20 && !l->white);
    CHECK((l = find_label("School run")) != NULL && l->x == 24 && l->y == 170 && l->w == 82 && l->h == 20 && l->lines == 1);
    CHECK((l = find_label("Team meeting")) != NULL && l->x == 312 && l->y == 170 && l->h == 40 && l->lines == 2);
    CHECK((l = find_label("18:00")) != NULL && l->x == 311 && l->y == 290);      /* 150 + 70 + 70 */
    CHECK((l = find_label("Thu")) != NULL && l->white && l->x == 311 && l->y == 19);
    CHECK((l = find_label("Mon")) != NULL && !l->white && l->x == 23 && l->y == 19);
    CHECK((l = find_label("Nov")) != NULL && l->y == 46);                        /* the month of the first column */
    CHECK(find_label("Dec") != NULL);                                            /* on a 1st of the month: Tue 1 Dec */
    for (int i = 0; i < g_n; i++)                                                /* every element inside the box, nothing in the last 8 px */
        CHECK(g_el[i].x >= 0 && g_el[i].y >= 0 && g_el[i].x + g_el[i].w <= 704 - 16 + 0 && g_el[i].y + g_el[i].h <= 464 - 16 + 2);
    for (int i = 0; i < g_n; i++)
        if (g_el[i].kind == CAL_EL_FRAME)
            CHECK(g_el[i].x == 308 && g_el[i].y == 146 + 0 && g_el[i].w == 90 && g_el[i].h == 68);   /* Team meeting: 2 lines */

    /* the same week in M */
    run(&e, 480, 320, NOW, 0);
    CHECK(g_st.cw == 64 && g_st.body_y == 131 && g_st.limit_y == 298 && !g_st.overflow);
    CHECK((l = find_label("Conference in Lyon")) != NULL && l->x == 151 && l->y == 68 && l->w == 178 && l->lines == 1);
    CHECK((l = find_label("Marie's birthday")) != NULL && l->x == 279 && l->y == 91 && l->w == 50 && l->h == 34 && l->lines == 2);

    /* ---- a box bigger than the reference: columns equal, grid centred, more room ---- */
    run(&e, 780, 520, NOW, 0);
    CHECK(g_st.cw == (780 - 32) / 7 && g_st.limit_y == 520 - 18 - 4);
    {
        const int gx = (780 - 7 * g_st.cw) / 2;
        const cal_week_el_t *mon = find_label("08:30");
        CHECK(mon != NULL && mon->x == gx + 7);
    }

    /* ---- hours: all-day ends at midnight; a timed event of 24 h is a bar; a long one that began before Monday ---- */
    evs_t b = { .n = 0 };
    allday(&b, 2026, 12, 4, 1, "Friday only");                                   /* end = Saturday 00:00: Saturday must stay free */
    timed(&b, at(2026, 11, 30, 9, 0), 24 * 60, "Exactly a day");                 /* a bar: Mon 09:00 to Tue 09:00 */
    timed(&b, at(2026, 12, 1, 22, 0), 4 * 60, "Night shift");                    /* 22:00 -> 02:00: stays on Tuesday */
    timed(&b, at(2026, 11, 29, 22, 0), 3 * 60, "Sunday late");                   /* began before Monday: its day is not here */
    sort(&b);
    run(&b, 704, 464, NOW, 0);
    CHECK(g_st.bars_ranked == 2 && g_st.skipped == 1);
    CHECK(g_st.timed[1] == 1 && g_st.placed[1] == 1);
    CHECK((l = find_label("22:00")) != NULL && l->x == 119);                     /* Tuesday */
    for (int i = 0; i < g_n; i++)
        if (g_el[i].kind == CAL_EL_RECT && g_el[i].y >= 74 && g_el[i].h >= 22 && g_el[i].h <= 40 && g_el[i].w < 600)
            CHECK(g_el[i].w == 96 - 6 || g_el[i].w == 2 * 96 - 6);               /* the Friday bar: one column; the day bar: Mon and Tue */

    /* a multi-day bar that starts before the week and ends after it covers the seven columns */
    evs_t w7 = { .n = 0 };
    w7.ev[w7.n++] = (cal_week_event_t){ at(2026, 11, 20, 0, 0), at(2026, 12, 20, 0, 0), true, "Holiday" };
    run(&w7, 704, 464, NOW, 0);
    CHECK(g_st.bars_ranked == 1 && g_st.state == CAL_WEEK_GRID);
    CHECK((l = find_label("Holiday")) != NULL && l->w == 7 * 96 - 6 - 16);

    /* ---- more than two bars on a day: the bars with no rank are counted in "+N" of the days they cover ---- */
    evs_t t3 = { .n = 0 };
    allday(&t3, 2026, 12, 1, 3, "A");
    allday(&t3, 2026, 12, 1, 2, "B");
    allday(&t3, 2026, 12, 2, 1, "C");                                            /* Wed: A and B are on (A Tue-Thu, B Tue-Wed): no rank left */
    allday(&t3, 2026, 12, 2, 1, "D");
    sort(&t3);
    run(&t3, 704, 464, NOW, 0);
    CHECK(g_st.bars_ranked == 2 && g_st.bars_hidden == 2);
    CHECK(g_st.more[2] == 2 && g_st.more[1] == 0 && g_st.more[3] == 0);
    CHECK((l = find_label("+2")) != NULL && l->x == 215 && l->y == g_st.body_y + 4);

    /* ---- the longest first: Mon-Wed gets rank 1 before Mon ---- */
    evs_t t4 = { .n = 0 };
    allday(&t4, 2026, 11, 30, 1, "Short");
    allday(&t4, 2026, 11, 30, 3, "Long one");
    sort(&t4);
    run(&t4, 704, 464, NOW, 0);
    {
        const cal_week_el_t *lo = find_label("Long one"), *sh = find_label("Short");
        CHECK(lo != NULL && sh != NULL && lo->y < sh->y);
    }

    /* ---- a busy day: one-line titles and "+N" (the mockup calendar_week_l_busy: nine on Thursday) ---- */
    evs_t bz = e;
    for (int k = 0; k < 6; k++)
        timed(&bz, at(2026, 12, 3, 7 + k, 45), 20, "Some long meeting title");
    sort(&bz);
    run(&bz, 704, 464, NOW, 0);
    CHECK(g_st.timed[3] == 9 && g_st.one_line[3] && g_st.placed[3] == 5 && g_st.more[3] == 4);
    CHECK(!g_st.one_line[0] && !g_st.one_line[4]);                               /* only the column that does not fit */
    CHECK((l = find_label("+4")) != NULL && l->x == 311 && l->y == 400);
    {
        int n_one = 0;
        for (int i = 0; i < g_n; i++)
            if (g_el[i].kind == CAL_EL_LABEL && g_el[i].x == 312 && g_el[i].lines == 1) n_one++;
        CHECK(n_one == 5);
    }
    /* the "+N" is never cut: it ends above the limit; no block is cut either */
    for (int i = 0; i < g_n; i++)
        CHECK(g_el[i].kind == CAL_EL_RECT || g_el[i].kind == CAL_EL_FRAME || g_el[i].y + g_el[i].h <= g_st.limit_y || g_el[i].y < 70);
    run(&bz, 480, 320, NOW, 0);
    CHECK(g_st.one_line[3] && g_st.placed[3] == 3 && g_st.more[3] == 6);         /* M, two ranks: 3 blocks and "+6" (calendar_week_m_busy) */

    /* ---- the cap of the reader: hatched days, "+N" in the column where it stopped ---- */
    evs_t cp = { .n = 0 };
    timed(&cp, at(2026, 11, 30, 8, 30), 30, "School run");
    timed(&cp, at(2026, 12, 1, 9, 0), 30, "Dentist");
    timed(&cp, at(2026, 12, 2, 8, 30), 30, "School run");
    timed(&cp, at(2026, 12, 3, 9, 0), 30, "Standup");
    timed(&cp, at(2026, 12, 3, 11, 0), 30, "Design review");
    run(&cp, 704, 464, NOW, 5 + 7);
    CHECK(g_st.capped_col == 3 && count_kind(CAL_EL_HATCH) == 3);
    CHECK(g_st.more[3] == 7 && g_st.placed[3] == 2);
    CHECK((l = find_label("+7")) != NULL && l->x == 311);
    for (int i = 0; i < g_n; i++)
        if (g_el[i].kind == CAL_EL_HATCH)
            CHECK(g_el[i].y == 72 && g_el[i].h == 442 - 72 && g_el[i].w == 90 && g_el[i].x % 96 == 404 % 96);
    run(&cp, 704, 464, NOW, 5);                                                  /* in_window = count: nothing was cut */
    CHECK(g_st.capped_col == -1 && count_kind(CAL_EL_HATCH) == 0);
    run(&cp, 704, 464, NOW, 3);                                                  /* in_window below count: not a cap either */
    CHECK(g_st.capped_col == -1 && count_kind(CAL_EL_HATCH) == 0);
    {
        evs_t last = { .n = 0 };                                                 /* the last event read is on Sunday: no hatched day, "+N" there */
        timed(&last, at(2026, 12, 6, 11, 0), 30, "Brunch");
        run(&last, 704, 464, NOW, 4);
        CHECK(g_st.capped_col == 6 && count_kind(CAL_EL_HATCH) == 0 && g_st.more[6] == 3);
    }
    {
        evs_t one = { .n = 0 };                                                  /* the cap on the first day: the six others are hatched */
        timed(&one, at(2026, 11, 30, 9, 0), 30, "Early");
        run(&one, 704, 464, NOW, 40);
        CHECK(g_st.capped_col == 0 && count_kind(CAL_EL_HATCH) == 6 && g_st.more[0] == 39);
    }

    /* ---- an empty week: the headers and the top rule only ---- */
    evs_t none = { .n = 0 };
    run(&none, 704, 464, NOW, 0);
    CHECK(g_st.state == CAL_WEEK_EMPTY);
    CHECK(count_kind(CAL_EL_RECT) == 1 + 1);                                     /* the rule and today's header */
    CHECK(find_label("08:30") == NULL && find_label("Thu")->white);
    run(&none, 480, 320, NOW, 0);
    CHECK(g_st.state == CAL_WEEK_EMPTY && count_kind(CAL_EL_RECT) == 2);
    {
        int x, y;
        calendar_week_message_pos(CAL_VIEW_WEEK_L, true, &x, &y);
        CHECK(x == 24 && y == 73);
        calendar_week_message_pos(CAL_VIEW_WEEK_M, true, &x, &y);
        CHECK(x == 24 && y == 65);
        calendar_week_message_pos(CAL_VIEW_WEEK_L, false, &x, &y);
        CHECK(x == 16 && y == 11);
    }

    /* ---- the week follows `now`: with the clock on the next week, the events of this one are not in it (Sunday 20 December) ---- */
    run(&e, 704, 464, at(2026, 12, 20, 10, 0), 0);
    CHECK(g_st.state == CAL_WEEK_EMPTY && g_st.today_col == 6 && count_kind(CAL_EL_FRAME) == 0 && g_st.skipped >= 10);

    /* ---- the window: an event of Sunday 23:30 is in the week, one of Monday 00:00 of the next week is not given ---- */
    evs_t edge = { .n = 0 };
    timed(&edge, at(2026, 12, 6, 23, 30), 20, "Late");
    timed(&edge, at(2026, 12, 7, 0, 0), 20, "Next week");
    sort(&edge);
    run(&edge, 704, 464, NOW, 0);
    CHECK(g_st.placed[6] == 1 && g_st.skipped == 1 && find_label("Next week") == NULL);

    /* ---- DST: the Sunday of 25 h and of 23 h keep their events in Sunday's column ---- */
    {
        evs_t d1 = { .n = 0 };
        timed(&d1, at(2026, 10, 25, 23, 30), 20, "Sunday night");
        timed(&d1, at(2026, 10, 26, 0, 10), 20, "Monday after");
        sort(&d1);
        run(&d1, 704, 464, at(2026, 10, 22, 12, 0), 0);
        CHECK(g_st.placed[6] == 1 && g_st.skipped == 1);
        evs_t d2 = { .n = 0 };
        timed(&d2, at(2026, 3, 29, 3, 30), 20, "After the jump");
        timed(&d2, at(2026, 3, 29, 1, 30), 20, "Before the jump");
        sort(&d2);
        run(&d2, 704, 464, at(2026, 3, 26, 12, 0), 0);
        CHECK(g_st.placed[6] == 2);
    }

    /* ---- a title that is empty is "(untitled)"; an event with no end and no title is still a block ---- */
    evs_t u = { .n = 0 };
    u.ev[u.n++] = (cal_week_event_t){ at(2026, 12, 2, 9, 0), at(2026, 12, 2, 9, 0), false, NULL };
    u.ev[u.n++] = (cal_week_event_t){ at(2026, 12, 2, 10, 0), at(2026, 12, 2, 11, 0), false, "" };
    run(&u, 704, 464, NOW, 0);
    CHECK(g_st.placed[2] == 2 && find_label("(untitled)") != NULL);

    /* ---- the worst case of the data: 32 events on one day, and spread: the table is never too small ---- */
    evs_t big = { .n = 0 };
    for (int k = 0; k < 32; k++)
        timed(&big, at(2026, 12, 1 + k % 7 - 1 + 0, 8 + k / 7, k % 60), 30, "A fairly long title here");
    sort(&big);
    run(&big, 704, 464, NOW, 40);
    CHECK(!g_st.overflow && g_n <= CAL_WEEK_MAX_EL);
    printf("32 events spread: %d elements (table %d)\n", g_n, CAL_WEEK_MAX_EL);
    evs_t one_day = { .n = 0 };
    for (int k = 0; k < 32; k++)
        timed(&one_day, at(2026, 12, 3, 6 + k / 2, (k % 2) * 30), 20, "Meeting");
    run(&one_day, 704, 464, NOW, 0);
    CHECK(!g_st.overflow && g_st.placed[3] + g_st.more[3] == 32 && g_st.placed[3] == 6 && g_st.more[3] == 26);

    /* a tiny table: overflow is reported, nothing is written past it */
    {
        const cal_week_input_t in = { 704, 464, (time_t)NOW, e.n, get, &e, 0, { fake_lines, fake_width, NULL }, TIME_FORMAT_24H };
        cal_week_stats_t st;
        const int n = calendar_week_layout(&in, g_el, 10, &st);
        CHECK(n == 10 && st.overflow);
    }

    printf("calendar_week_layout: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
