/* Host test of widget_align.c (no ESP-IDF, no LVGL): fw#79, "Send notif: 0" after the update of the clock.
 *
 * The update manager stamps a widget on the wall clock and later asks widget_align_due_in_ms() for the next wake-up.
 * The stamp used to be the time at which the CYCLE started; the clock widget is updated later in that cycle
 * (after the widgets ahead of it in the list and the e-paper flush they start: 3 to 13 s on the board), so the
 * minute it shows is the one of its real update, not of the start. With the stamp of the start, the clock was
 * believed to have served the previous mark and the next update was due before the end of the cycle: 0 ms.
 * Inputs below are read in ~/ekos-logs/serial-2026-12-04.log (wall clock of the logger, local time).
 * Usage: sh run-align.sh  (exit status 0 = every check passed) */
#include "widget_align.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int failures, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define OFFSET_S 3600   /* local time of the journals is UTC+1 */
#define I5       300000U

/* local wall clock 2026-12-04 hh:mm:ss.mmm to UTC ms */
static int64_t at(int h, int m, int s, int ms)
{
    struct tm t = { .tm_year = 126, .tm_mon = 11, .tm_mday = 4, .tm_hour = h, .tm_min = m, .tm_sec = s };
    return ((int64_t)timegm(&t) - OFFSET_S) * 1000 + ms;
}

/* One cycle as the update manager runs it. start = the cycle starts (`current_time`), call = the update function of
 * the clock runs, end = the cycle ends (the recomputation before wake_coordinator_set). `stamp_at_call` = the fix.
 * Returns the delay sent to the power manager. */
static int64_t cycle_delay(int64_t start, int64_t call, int64_t end, int stamp_at_call)
{
    int64_t stamp = stamp_at_call ? call : start;
    return widget_align_due_in_ms(stamp, end, OFFSET_S, I5);
}

static void check_journal_case(const char *name, int64_t start, int64_t call, int64_t end, int64_t next_boundary_utc_ms)
{
    int64_t old = cycle_delay(start, call, end, 0);
    int64_t fix = cycle_delay(start, call, end, 1);
    CHECK(old == 0, "%s: the old stamp gives %lld ms (the bug is 0)", name, (long long)old);
    CHECK(fix > 0, "%s: the fix still gives %lld ms", name, (long long)fix);
    /* the wake-up falls LEAD before the next mark (the one after the minute the clock showed) */
    CHECK(end + fix == next_boundary_utc_ms - WIDGET_ALIGN_LEAD_MS, "%s: wake at %lld, expected %lld", name,
          (long long)(end + fix), (long long)(next_boundary_utc_ms - WIDGET_ALIGN_LEAD_MS));
}

static void test_journal(void)
{
    /* 14:40 cycle (timer wake 14:39:50, update manager at 14:39:57.8, clock showed 14:40 at 14:40:03.9) */
    check_journal_case("14:40", at(14, 39, 57, 800), at(14, 40, 3, 900), at(14, 40, 5, 913), at(14, 45, 0, 0));
    /* 10:05 cycle (end of a config session at 10:04:52.1, clock showed 10:05 at 10:05:05.2): 13 s of flushes before it */
    check_journal_case("10:05", at(10, 4, 52, 100), at(10, 5, 5, 160), at(10, 5, 7, 169), at(10, 10, 0, 0));
    /* 11:05 cycle (start 11:04:57.6, clock showed 11:05 at 11:05:10.6) */
    check_journal_case("11:05", at(11, 4, 57, 560), at(11, 5, 10, 600), at(11, 5, 12, 605), at(11, 10, 0, 0));
}

/* The cases that worked before keep working. The update shows the minute of (call + AHEAD); a call at or after
 * (mark - AHEAD) serves that mark, and the next wake is LEAD before the mark that follows: in the future, at most
 * one interval away, on that point exactly. A call BEFORE (mark - AHEAD) served the previous mark: "due now" (0) is
 * then the right answer with either stamp (the board has to wake again to show the mark), see test_due_now. */
static void test_no_regression(void)
{
    int64_t mark = at(14, 40, 0, 0);
    int n = 0;
    for (int64_t call = mark - WIDGET_ALIGN_DISPLAY_AHEAD_MS; call <= mark + 40000; call += 250)
        for (int cycle_ms = 500; cycle_ms <= 20000; cycle_ms += 500)
        {
            int64_t end = call + cycle_ms;
            if (end > mark + 40000)
                continue;
            int64_t d = widget_align_due_in_ms(call, end, OFFSET_S, I5);
            n++;
            CHECK(d > 0, "call %lld ms from the mark, cycle %d ms: delay %lld", (long long)(call - mark), cycle_ms, (long long)d);
            CHECK(d <= (int64_t)I5, "delay %lld > interval", (long long)d);
            int64_t wake_local = (end + d + OFFSET_S * 1000LL + WIDGET_ALIGN_LEAD_MS) % I5;
            CHECK(wake_local == 0, "wake is not LEAD before a mark (%lld)", (long long)wake_local);
        }
    CHECK(n > 1000, "only %d cases", n);
    /* 11:00 cycle of the journal: start 11:00:00.1 (after the mark), clock at 11:00:06.6 */
    int64_t d = cycle_delay(at(11, 0, 0, 100), at(11, 0, 6, 600), at(11, 0, 8, 640), 1);
    CHECK(at(11, 0, 8, 640) + d == at(11, 5, 0, 0) - WIDGET_ALIGN_LEAD_MS, "11:00 cycle wakes at %lld", (long long)d);
}

/* A real "due now" stays 0: a clock updated more than AHEAD before the mark shows the previous mark, and the
 * cycle ends after (mark - LEAD) of the following one only if it is long. So a floor on the delay would hide this. */
static void test_due_now(void)
{
    int64_t mark = at(14, 40, 0, 0);
    int64_t call = mark - 3000;   /* shows 14:35 */
    CHECK(widget_align_due_in_ms(call, call + 2000, OFFSET_S, I5) == 0, "early call is due now");
    /* a one-minute clock whose cycle lasts longer than 50 s: due now again at the end */
    CHECK(widget_align_due_in_ms(mark, mark + 55000, OFFSET_S, 60000) == 0, "overlong cycle of a 1 min clock is due now");
}

/* The pairs (start of the cycle, call of the update) for which the old stamp gave 0 although the call had served
 * the mark: a window, not one case. The fix gives a delay for every pair where the call serves the mark. */
static void test_old_bug_window(void)
{
    int bad = 0, total = 0;
    int64_t mark = at(14, 40, 0, 0);
    for (int64_t start = mark - 10000; start <= mark + 5000; start += 100)
        for (int delay_ms = 0; delay_ms <= 15000; delay_ms += 100)
        {
            int64_t call = start + delay_ms, end = call + 2000;
            if (call < mark - WIDGET_ALIGN_DISPLAY_AHEAD_MS)
                continue;                       /* really due now, see test_due_now */
            total++;
            CHECK(cycle_delay(start, call, end, 1) > 0, "fix gives 0 for start %lld delay %d", (long long)(start - mark), delay_ms);
            if (cycle_delay(start, call, end, 0) == 0)
                bad++;
        }
    CHECK(bad > 0, "no case of the old bug found");
    printf("old stamp: delay 0 in %d of %d (start, call) pairs where the call serves the mark; fix: 0 of %d\n", bad, total, total);
}


/* ---------- the minute of the corner of indoor_climate against the clock's (climate-time) ----------
 *
 * Journal ~/ekos-logs/serial-2026-12-04.log (see ~/ekos-recovery/climate-time/REPORT.md). indoor_climate is ahead of
 * the clock in the list. The update manager updated them one after the other: the e-paper flush that follows an update
 * holds the LVGL lock (climate: 3.1 s from the call to the last flush, measured 2.9 to 3.4 s; clock alone: 1 s), the
 * next update runs after it, so the climate took the time 3 s (up to 13 s) before the clock. At a minute mark the
 * climate showed the previous minute in the first refresh, was "due again" and was redrawn a flush later (three
 * flushes where one is enough); with a wake 5.2 s or more before the mark the second draw still showed the previous
 * minute and the two widgets stayed on two minutes until a second cycle.
 *
 * The model below replays the loop of update_manager_task.c on two widgets with the real widget_align functions:
 * OLD = one widget per update, no wait; NEW = the due aligned widgets in one batch (one time), and the wait for the mark. */
typedef struct { int64_t stamp; int shown_min; int updates; } wsim_t;     /* shown_min: minutes of the day, -1 = none */
typedef struct { int64_t panel_end; int64_t again; int batches; int flush_ms_total; } csim_t;

static int minute_of_day(int64_t utc_ms)
{
    int64_t local_s = widget_align_display_time_s(utc_ms) + OFFSET_S;
    return (int)((local_s % 86400) / 60);
}

#define FLUSH_CLIMATE_MS 3100   /* call to last flush with the climate in the dirty area (journal: 2.9 to 3.4 s) */
#define FLUSH_CLOCK_MS   1000   /* the clock alone (journal: 1.0 s) */
#define END_PAD_MS       1000   /* last flush to the end of the refresh */

static int64_t s_lock_free, s_now;
static int s_batches;
static int64_t s_flush_total;

/* one update of the set `set` (indices into w[]): optional wait, then the call after the lock */
static void sim_update(wsim_t *w, const int *set, int n, int new_code)
{
    int64_t wait = 0;
    if (new_code)
        for (int i = 0; i < n; i++)
        {
            int64_t x = widget_align_wait_ms(s_now, OFFSET_S, I5);
            if (x > wait) wait = x;
        }
    s_now += wait;
    int64_t call = s_now > s_lock_free ? s_now : s_lock_free;
    int has_climate = 0;
    for (int i = 0; i < n; i++)
    {
        w[set[i]].shown_min = minute_of_day(call);
        w[set[i]].stamp = call;
        w[set[i]].updates++;
        has_climate |= (set[i] == 0);
    }
    int f = has_climate ? FLUSH_CLIMATE_MS : FLUSH_CLOCK_MS;
    s_lock_free = call + f;
    s_flush_total += f;
    s_batches++;
    s_now = call + 5;
}

/* present[i]: widget i is on the screen; order: list order is 0 then 1 (climate, clock) unless clock_first */
static csim_t sim_cycle(wsim_t *w, const int present[2], int clock_first, int64_t start, int new_code)
{
    int order[2] = { clock_first ? 1 : 0, clock_first ? 0 : 1 };
    s_now = start; s_lock_free = start; s_batches = 0; s_flush_total = 0;
    for (int k = 0; k < 2; k++)
    {
        int i = order[k];
        if (!present[i]) continue;
        int due = (w[i].stamp == 0) || widget_align_due_in_ms(w[i].stamp, s_now, OFFSET_S, I5) == 0;
        for (int pass = 0; pass < 2; pass++)       /* pass 0: the interval ran out; pass 1: the merge */
        {
            if (pass == 1) due = widget_align_due_in_ms(w[i].stamp, s_now, OFFSET_S, I5) < 5000;
            if (!due) continue;
            int set[2], n = 0;
            if (new_code)
            {
                for (int j = 0; j < 2; j++)
                    if (present[j] && (j == i || widget_align_due_in_ms(w[j].stamp, s_now, OFFSET_S, I5) < 5000 || w[j].stamp == 0))
                        set[n++] = j;
            }
            else
                set[n++] = i;
            sim_update(w, set, n, new_code);
        }
    }
    csim_t r = { .panel_end = s_lock_free + END_PAD_MS, .batches = s_batches, .flush_ms_total = (int)s_flush_total };
    int64_t again = INT64_MAX;
    for (int i = 0; i < 2; i++)
        if (present[i])
        {
            int64_t d = widget_align_due_in_ms(w[i].stamp, r.panel_end, OFFSET_S, I5);
            if (d < again) again = d;
        }
    r.again = again;
    return r;
}

static void sim_init(wsim_t *w, int64_t mark)
{
    /* both updated at the previous mark, 1 s after it (a settled board) */
    for (int i = 0; i < 2; i++)
    {
        w[i].stamp = mark - 300000 + 1000;
        w[i].shown_min = minute_of_day(w[i].stamp);
        w[i].updates = 0;
    }
}

static void test_corner_vs_clock(void)
{
    int64_t mark = at(14, 40, 0, 0);
    int mark_min = 14 * 60 + 40;
    const int both[2] = { 1, 1 }, only_climate[2] = { 1, 0 }, only_clock[2] = { 0, 1 };

    /* 1. cycles of the journal that started before the mark (start = first call of the climate, 2026-12-04) */
    struct { const char *name; int64_t start; } j[] = {
        { "14:40 timer cycle, start 14:39:57.8", at(14, 39, 57, 800) },
        { "16:30 timer cycle, start 16:29:57.97 (fix image)", 0 },
        { "20:10 timer cycle, start 20:09:57.8", 0 },
    };
    int64_t base[3] = { mark, at(16, 30, 0, 0), at(20, 10, 0, 0) };
    j[1].start = base[1] - 2030; j[2].start = base[2] - 2184;
    for (int k = 0; k < 3; k++)
    {
        int m = (int)(((base[k] / 1000 + OFFSET_S) % 86400) / 60);
        wsim_t a[2], b[2];
        sim_init(a, base[k]); sim_init(b, base[k]);
        csim_t o = sim_cycle(a, both, 0, j[k].start, 0);
        csim_t n = sim_cycle(b, both, 0, j[k].start, 1);
        CHECK(a[0].shown_min == m && a[1].shown_min == m, "%s: old final %d/%d (the merge saves it)", j[k].name, a[0].shown_min, a[1].shown_min);
        CHECK(b[0].shown_min == m && b[1].shown_min == m, "%s: new final %d/%d", j[k].name, b[0].shown_min, b[1].shown_min);
        CHECK(o.batches == 3 && o.flush_ms_total == 2 * FLUSH_CLIMATE_MS + FLUSH_CLOCK_MS, "%s: old %d flushes, %d ms", j[k].name, o.batches, o.flush_ms_total);
        CHECK(n.batches == 1, "%s: new %d flushes (one refresh)", j[k].name, n.batches);
        CHECK(n.again > 0 && o.again > 0, "%s: a second cycle at once (old %lld, new %lld)", j[k].name, (long long)o.again, (long long)n.again);
        printf("  %-52s old: %d flushes %.1f s of lock, new: %d flush %.1f s\n", j[k].name, o.batches, o.flush_ms_total / 1000.0,
               n.batches, n.flush_ms_total / 1000.0);
    }

    /* 2. a wake earlier than the journal's 2.2 s before the mark (the restore of the e-paper basemap shorter, a
     * config session that ends just before the mark): every start from LEAD before the mark to a few seconds after,
     * the climate ahead of the clock, the clock ahead of the climate, alone. */
    int old_split = 0, old_double = 0, old_wrong = 0, total = 0;
    for (int clock_first = 0; clock_first <= 1; clock_first++)
        for (int64_t start = mark - WIDGET_ALIGN_LEAD_MS; start <= mark + 6000; start += 100)
        {
            wsim_t a[2], b[2];
            sim_init(a, mark); sim_init(b, mark);
            csim_t o = sim_cycle(a, both, clock_first, start, 0);
            csim_t n = sim_cycle(b, both, clock_first, start, 1);
            total++;
            /* NEW: same minute on both, the minute of the mark, in one refresh, nothing due at once */
            CHECK(b[0].shown_min == b[1].shown_min, "start %lld: new shows %d and %d", (long long)(start - mark), b[0].shown_min, b[1].shown_min);
            CHECK(b[0].shown_min == mark_min, "start %lld: new shows %d, not the mark %d", (long long)(start - mark), b[0].shown_min, mark_min);
            CHECK(n.batches == 1, "start %lld: new %d flushes", (long long)(start - mark), n.batches);
            CHECK(n.again > 0, "start %lld: new is due at once (%lld)", (long long)(start - mark), (long long)n.again);
            if (a[0].shown_min != a[1].shown_min) old_split++;
            if (o.batches > 2) old_double++;
            if (a[0].shown_min != mark_min || a[1].shown_min != mark_min || o.again == 0) old_wrong++;
        }
    CHECK(old_split > 0, "the old code never split the minute (%d)", old_split);
    printf("  starts from mark-10 s to mark+6 s (%d cases, both orders): old: minutes differ in %d, more than 2 flushes in %d, "
           "wrong or redone in %d; new: 0, 1 flush, the mark minute\n", total, old_split, old_double, old_wrong);

    /* 3. alone on the screen: the climate, the clock (the layouts without the other) */
    for (int only = 0; only < 2; only++)
        for (int64_t start = mark - WIDGET_ALIGN_LEAD_MS; start <= mark + 6000; start += 100)
        {
            wsim_t b[2];
            sim_init(b, mark);
            csim_t n = sim_cycle(b, only ? only_clock : only_climate, 0, start, 1);
            int sm = b[only].shown_min;
            CHECK(sm == mark_min, "alone %d, start %lld: shows %d", only, (long long)(start - mark), sm);
            CHECK(n.batches == 1 && n.again > 0, "alone %d, start %lld: %d flushes, again %lld", only, (long long)(start - mark), n.batches, (long long)n.again);
        }
}

static void test_display_time_and_wait(void)
{
    int64_t mark = at(14, 40, 0, 0);
    /* the rule of the clock, unchanged: (now + 2 s) in whole seconds */
    CHECK(widget_align_display_time_s(mark) == mark / 1000 + 2, "display time at the mark");
    CHECK(widget_align_display_time_s(mark + 999) == mark / 1000 + 2, "display time floors the second");
    CHECK(widget_align_display_time_s(mark - 2001) == mark / 1000 - 1, "display time, just before: %lld", (long long)widget_align_display_time_s(mark - 2001));

    /* the wait: nothing when the screen will already show the mark or when the mark is further than LEAD - AHEAD */
    CHECK(widget_align_wait_ms(mark - 2000, OFFSET_S, I5) == 0, "on the mark: no wait");
    CHECK(widget_align_wait_ms(mark - 1999, OFFSET_S, I5) == 0, "after it: no wait");
    CHECK(widget_align_wait_ms(mark + 20000, OFFSET_S, I5) == 0, "20 s after: no wait");
    CHECK(widget_align_wait_ms(mark - 2200, OFFSET_S, I5) == 200, "the journal's wake: wait 0.2 s (%lld)", (long long)widget_align_wait_ms(mark - 2200, OFFSET_S, I5));
    CHECK(widget_align_wait_ms(mark - 5000, OFFSET_S, I5) == 3000, "5 s early: wait 3 s");
    CHECK(widget_align_wait_ms(mark - 10000, OFFSET_S, I5) == 8000, "10 s early: wait 8 s (LEAD - AHEAD)");
    CHECK(widget_align_wait_ms(mark - 10001, OFFSET_S, I5) == 0, "more than that: the wake for that mark has not happened, no wait");
    CHECK(widget_align_wait_ms(mark - 12000, OFFSET_S, I5) == 0, "12 s early: no wait");
    /* interval of one hour: the mark is the hour */
    CHECK(widget_align_wait_ms(at(15, 0, 0, 0) - 4000, OFFSET_S, 3600000U) == 2000, "1 h interval, 4 s early: wait 2 s");
    CHECK(widget_align_wait_ms(at(14, 40, 0, 0) - 4000, OFFSET_S, 3600000U) == 0, "1 h interval, 14:40 is not a mark");
    /* whatever the time, never more than 8 s and the call after the wait shows the mark */
    for (int64_t t = mark - 15000; t <= mark + 15000; t += 37)
    {
        int64_t wt = widget_align_wait_ms(t, OFFSET_S, I5);
        CHECK(wt >= 0 && wt <= WIDGET_ALIGN_LEAD_MS - WIDGET_ALIGN_DISPLAY_AHEAD_MS, "wait %lld", (long long)wt);
        if (wt > 0)
            CHECK(minute_of_day(t + wt) == 14 * 60 + 40 && widget_align_due_in_ms(t + wt, t + wt + 5000, OFFSET_S, I5) > 0, "after the wait at %lld", (long long)(t - mark));
    }
}

static void test_elapsed(void)
{
    CHECK(widget_align_elapsed_ms(1000, 400) == 600, "plain");
    CHECK(widget_align_elapsed_ms(1000, 1000) == 0, "equal");
    CHECK(widget_align_elapsed_ms(1000, 1500) == 0, "stamp ahead (took after the cycle time) is 0, not 2^32-500");
    CHECK(widget_align_elapsed_ms(5, 0xFFFFFF00U) == 261, "counter wrap: %u", widget_align_elapsed_ms(5, 0xFFFFFF00U));
    CHECK(widget_align_elapsed_ms(0, 0xFFFFFFFFU) == 1, "wrap by one");
}

int main(void)
{
    test_journal();
    test_no_regression();
    test_due_now();
    test_old_bug_window();
    test_elapsed();
    printf("corner of indoor_climate against the clock:\n");
    test_corner_vs_clock();
    test_display_time_and_wait();
    printf("%d checks, %d failure(s)\n", checks, failures);
    return failures ? 1 : 0;
}
