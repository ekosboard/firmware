#ifndef ICAL_PRIV_H
#define ICAL_PRIV_H

/* Internal to the component: dates, zones, recurrence rules. Not a public interface. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ------------------------------------------------------------------ civil dates (no libc time, no TZ variable) */

int64_t ical_days_from_civil(int64_t y, int m, int d);          /* days since 1970-01-01 */
void    ical_civil_from_days(int64_t days, int *y, int *m, int *d);
int     ical_weekday(int64_t days);                             /* 0 = Sunday .. 6 = Saturday */
int     ical_days_in_month(int y, int m);
int64_t ical_floor_div(int64_t a, int64_t b);                   /* b > 0 */

/* ------------------------------------------------------------------ recurrence rules */

#define ICAL_BYDAY_MAX      16
#define ICAL_BYMONTHDAY_MAX 31
#define ICAL_SETPOS_MAX     8

typedef enum { ICAL_FREQ_DAILY = 1, ICAL_FREQ_WEEKLY, ICAL_FREQ_MONTHLY, ICAL_FREQ_YEARLY } ical_freq_t;
typedef enum { ICAL_UNTIL_NONE = 0, ICAL_UNTIL_DATE, ICAL_UNTIL_LOCAL, ICAL_UNTIL_UTC } ical_until_kind_t;

typedef struct {
    uint8_t     freq;
    uint16_t    interval;               /* >= 1 */
    int32_t     count;                  /* 0 = none */
    uint8_t     until_kind;
    int64_t     until;                  /* DATE: days; LOCAL: naive seconds; UTC: UTC seconds */
    uint8_t     nbyday;
    struct { int8_t ord; uint8_t wd; } byday[ICAL_BYDAY_MAX];   /* ord 0 = every, +-1..5 = rank; wd 0 = Sunday */
    uint8_t     nbymonthday;
    int8_t      bymonthday[ICAL_BYMONTHDAY_MAX];                /* +-1..31 */
    uint16_t    bymonth;                /* bit m for month m (1..12); 0 = none */
    uint8_t     nsetpos;
    int16_t     bysetpos[ICAL_SETPOS_MAX];
    uint8_t     wkst;                   /* 0 = Sunday, 1 = Monday (default) */
} ical_rrule_t;

typedef enum { ICAL_RR_OK = 0, ICAL_RR_UNSUPPORTED, ICAL_RR_INVALID } ical_rr_status_t;

/* text: the value of an RRULE (not NUL-terminated necessarily: len). reason: a static text when not OK. */
ical_rr_status_t ical_rrule_parse(const char *text, size_t len, ical_rrule_t *r, const char **reason);

/* Called with each day (days since 1970) of the series, in order, from the first one (dtstart_day or later).
 * Returns false to stop. */
typedef bool (*ical_day_fn)(void *user, int64_t day);

typedef enum { ICAL_GEN_DONE = 0, ICAL_GEN_LIMIT } ical_gen_t;

/* Days of the series that has its first instance on dtstart_day, in order, until fn says stop, COUNT is reached, or
 * 4000 empty periods in a row / 200000 periods were looked at (ICAL_GEN_LIMIT). The periods that end before lo_day
 * are skipped without being built when the rule has no COUNT (days before lo_day may still be reported). UNTIL is
 * NOT applied (it depends on the zone): the caller stops at it. scratch holds the days of one period (cap entries:
 * 372 for a yearly rule); a period with more than cap days gives ICAL_GEN_LIMIT. */
ical_gen_t ical_rrule_generate(const ical_rrule_t *r, int64_t dtstart_day, int64_t lo_day,
                               int32_t *scratch, size_t cap, ical_day_fn fn, void *user);

/* ------------------------------------------------------------------ zones */

#define ICAL_POSIX_NAME_MAX 8

typedef struct {
    char    type;                       /* 'M' month.week.day, 'J' julian (no Feb 29), 'N' day of year from 0 */
    int     m, w, d;                    /* M */
    int     n;                          /* J, N */
    int     time;                       /* seconds after local midnight (may be negative or more than a day) */
} ical_posix_rule_t;

typedef struct {
    int                 std_off;        /* seconds EAST of UTC */
    int                 dst_off;
    bool                has_dst;
    ical_posix_rule_t   start, end;
} ical_posix_t;

/* false when the string is not a POSIX zone this code reads (the caller then uses UTC). */
bool ical_posix_parse(const char *s, ical_posix_t *out);

typedef struct {
    int64_t         dtstart_wall;       /* naive seconds of the first onset, in the time in force BEFORE it */
    int32_t         off_from, off_to;   /* seconds east */
    bool            has_rule;
    ical_rrule_t    rule;
    uint16_t        rdate_first, rdate_count;
} ical_obs_t;

typedef enum { ICAL_ZONE_UTC = 0, ICAL_ZONE_POSIX, ICAL_ZONE_VTZ } ical_zone_kind_t;

typedef struct {
    ical_zone_kind_t    kind;
    ical_posix_t        posix;
    const char         *tzid;           /* VTZ: points into the feed */
    size_t              tzid_len;
    const ical_obs_t   *obs;
    uint16_t            obs_count;
    const int64_t      *rdates;         /* pool of the context */
    int32_t             scratch[64];    /* days of one period of an observance rule */
} ical_zone_t;

int     ical_zone_offset_at(const ical_zone_t *z, int64_t utc);         /* seconds east, at that UTC instant */
/* UTC instant of a wall-clock time (naive seconds). A time that happens twice (clocks going back) is the first one,
 * a time that does not exist (clocks going forward) is read with the offset in force before the change. */
int64_t ical_zone_local_to_utc(const ical_zone_t *z, int64_t wall);

#endif
