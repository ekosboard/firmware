#ifndef TOUCH_WAKE_H
#define TOUCH_WAKE_H

/* The touch wake-up setting (API 0.11.0, GET/POST /api/system/config/touch-wake): hours of the day during which a touch on
 * the screen wakes the board from its light sleep.
 *
 * Pure logic, no ESP-IDF call (libc time only): gcc on the host tests it (tests/host/run.sh). The NVS side is
 * touch_wake_store.h, what the board can do right now is touch_wake_env.h, the route is
 * HTTP_server/api/system/config/cfg_touch_wake.c. The arming of the touch controller and the wake source are lot 2.
 *
 * A range is `start` .. `end` in MINUTES since midnight of the local time of the board (the timezone of
 * /api/system/config/timezone, applied to the C library by timezone_config_apply()): start 0..1439, end 1..1440 (1440 is
 * "24:00", the end of the day), end excluded. `end` before `start` passes midnight, `end` equal to `start` is refused.
 * `days` are the days on which the range STARTS: bit 0 monday ... bit 6 sunday; 0 = the list was not given, every day.
 * A range 22:00 -> 02:00 on monday ends tuesday at 02:00. The ranges may overlap: the board listens when any is open. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TOUCH_WAKE_MAX_RANGES   8       /* `max_ranges` of the API */
#define TOUCH_WAKE_DAYS_ALL     0x7F    /* the seven bits of `days` */
#define TOUCH_WAKE_DAY_COUNT    7
#define TOUCH_WAKE_DAY_MINUTES  1440

typedef struct {
    uint16_t start;                     /* minutes since midnight, 0..1439 */
    uint16_t end;                       /* minutes since midnight, 1..1440, never equal to start */
    uint8_t  days;                      /* bit 0 = monday .. bit 6 = sunday of the day the range starts; 0 = not given (every day) */
} touch_wake_range_t;

typedef struct {
    bool                enabled;
    uint8_t             count;          /* 0..TOUCH_WAKE_MAX_RANGES */
    touch_wake_range_t  ranges[TOUCH_WAKE_MAX_RANGES];
} touch_wake_cfg_t;

/* ------------------------------------------------------------------------------------------------------ text */

/* "HH:MM" on 24 hours, exactly 5 characters, 00:00..23:59. False: *minutes untouched. */
bool touch_wake_parse_start(const char *s, uint16_t *minutes);
/* The same, or "24:00"; "00:00" is NOT an end (use "24:00"): 1..1440. */
bool touch_wake_parse_end(const char *s, uint16_t *minutes);
/* "HH:MM" of 0..1440 minutes into out[6] ("24:00" for 1440). */
void touch_wake_format_minutes(uint16_t minutes, char out[6]);

/* "mon".."sun" (lower case, exact) -> 0..6; false for anything else (NULL included). */
bool        touch_wake_day_parse(const char *s, uint8_t *day);
const char *touch_wake_day_name(uint8_t day);       /* 0..6, "" outside */

/* ------------------------------------------------------------------------------------------------------ rules */

/* The default: off, no range. */
void touch_wake_cfg_default(touch_wake_cfg_t *cfg);
bool touch_wake_range_valid(const touch_wake_range_t *r);
/* count <= 8, every range valid, and not enabled with no range (a board on with nothing to listen to is what the API refuses). */
bool touch_wake_cfg_valid(const touch_wake_cfg_t *cfg);

/* The stored form: [0] version (1), [1] enabled (0 or 1), [2] count, then count x { start lo, start hi, end lo, end hi, days }.
 * 3 + 5 x count bytes, 43 at most. encode returns the length (0 when `cap` is too small or the configuration is not valid). */
#define TOUCH_WAKE_BLOB_VERSION     1
#define TOUCH_WAKE_BLOB_MAX         (3 + 5 * TOUCH_WAKE_MAX_RANGES)
size_t touch_wake_blob_encode(const touch_wake_cfg_t *cfg, uint8_t *out, size_t cap);
/* False for a blob of another version, of the wrong length, with a range that is not valid, or enabled with no range: *cfg is
 * then the default (off, nothing). Never a partial value. */
bool   touch_wake_blob_decode(const uint8_t *blob, size_t len, touch_wake_cfg_t *cfg);

/* ------------------------------------------------------------------------------------------------------ time */

/* Is the local time of `t` inside any range? Does NOT look at `enabled` (the decision does). Uses localtime_r(): the timezone of the
 * C library. A range open on monday at 22:00 -> 02:00 is open on tuesday at 01:59 and not at 02:00. */
bool touch_wake_ranges_open(const touch_wake_cfg_t *cfg, time_t t);

/* The first instant after `now` at which touch_wake_ranges_open() changes, in the same timezone; a boundary that does not change the
 * union (another range still open, or a day not listed) is skipped. False when it never changes (no range, or the ranges cover
 * every instant). The search covers the next 8 days, a week and a day: the pattern repeats weekly.
 * On the day the clock changes the boundary comes from mktime(): an hour off at the very most, when the wall-clock time of the
 * boundary does not exist (the spring gap) or happens twice (the autumn hour); every wake-up recomputes it from the real time. */
bool touch_wake_next_change(const touch_wake_cfg_t *cfg, time_t now, time_t *when);

/* ------------------------------------------------------------------------------------------------------ decision */

/* What the rest of the firmware knows (touch_wake_env.h fills it). */
typedef struct {
    bool available;                     /* a touch controller was started in this image */
    bool touch_ok;                      /* ... and answers (lot 2 reports a failure here) */
    bool battery_ok;                    /* the battery tier is NORMAL (USB plugged counts as NORMAL) */
    bool time_valid;                    /* the board has a time of day (widget_schedule_time_is_synced()) */
} touch_wake_env_t;

/* Why a board with the option on does not listen now: the strings of `inactive_reason`. */
typedef enum {
    TOUCH_WAKE_REASON_NONE = 0,
    TOUCH_WAKE_REASON_OUTSIDE_RANGE,
    TOUCH_WAKE_REASON_NO_TIME,
    TOUCH_WAKE_REASON_BATTERY,
    TOUCH_WAKE_REASON_TOUCH_ERROR,
} touch_wake_reason_t;

typedef struct {
    bool                active;         /* a touch would wake the board if it went to sleep now */
    touch_wake_reason_t reason;         /* NONE when active, when the option is off, or when no controller is available */
} touch_wake_decision_t;

/* active = enabled && available && touch_ok && battery_ok && time_valid && a range is open now. The reason when it is not (the option
 * on, a controller available), first that applies: no time, touch error, battery, outside of every range. It does not look for the
 * next change (touch_wake_next_change(): up to 144 calls of mktime() and localtime_r(), which the route has no use for). */
void touch_wake_decide(const touch_wake_cfg_t *cfg, const touch_wake_env_t *env, time_t now, touch_wake_decision_t *out);

const char *touch_wake_reason_str(touch_wake_reason_t reason);  /* "outside_range", "no_time", "battery", "touch_error"; "" for NONE */

#ifdef __cplusplus
}
#endif

#endif /* TOUCH_WAKE_H */
