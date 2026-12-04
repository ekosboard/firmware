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
    printf("%d checks, %d failure(s)\n", checks, failures);
    return failures ? 1 : 0;
}
