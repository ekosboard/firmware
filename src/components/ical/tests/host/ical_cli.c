/* Command line reader for the differential test (tests/host/diff_dateutil.py) and for looking at a feed by hand:
 *   ical_cli <feed.ics> <now_utc_seconds> <days_ahead> <posix_tz> [max_events]
 * Prints one line per event: start end all_day (UTC seconds), then the summary. */
#include "ical.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void logline(void *u, const char *m)
{
    (void)u;
    fprintf(stderr, "ical: %s\n", m);
}

int main(int argc, char **argv)
{
    if (argc < 5)
    {
        fprintf(stderr, "usage: %s feed.ics now days tz [max]\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f)
        return 2;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)n + 1);
    if (fread(buf, 1, (size_t)n, f) != (size_t)n)
        return 2;
    buf[n] = '\0';
    fclose(f);

    ical_options_t o = { .now = atoll(argv[2]), .board_tz = argv[4], .log = logline };
    o.window_end = o.now + atoll(argv[3]) * 86400;
    size_t max = argc > 5 ? (size_t)atoi(argv[5]) : 16;
    ical_event_t *ev = malloc(max * sizeof(*ev));
    size_t cnt = 0;
    ical_stats_t st;
    ical_status_t s = ical_parse(buf, (size_t)n, &o, ev, max, &cnt, &st);
    printf("# status %d %s\n", s, ical_status_text(s));
    for (size_t i = 0; i < cnt; i++)
        printf("%lld %lld %d %s\n", (long long)ev[i].start, (long long)ev[i].end, ev[i].all_day, ev[i].summary);
    free(ev);
    free(buf);
    return 0;
}
