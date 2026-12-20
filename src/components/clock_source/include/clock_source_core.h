#ifndef CLOCK_SOURCE_CORE_H
#define CLOCK_SOURCE_CORE_H

/* Where the time of the board comes from, and what the app may change (fw#68). Pure C, no ESP-IDF call: gcc tests it on
 * the host (tests/host/run.sh). clock_source.c holds the clock, the lock and the RTC memory around it.
 *
 * The board has two ways to get the time: SNTP (each time the Wi-Fi is joined, if a server answers) and the app
 * (POST /api/system/config/time). SNTP is the better one and wins: the app's time is ignored while SNTP set the clock
 * less than CLOCK_SNTP_GUARD_S ago. Nothing is stored in flash: the clock of the chip keeps the time while it sleeps and
 * across a software restart, and the little state below (which source set it, and when) sits in RTC memory next to it. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

    /* The range the app may give: 2026-01-01 00:00:00 UTC (included) to 2100-01-01 00:00:00 UTC (excluded). */
#define CLOCK_EPOCH_MIN         1767225600LL
#define CLOCK_EPOCH_MAX         4102444800LL
    /* SNTP set the clock less than this ago: the time of the app is not applied. */
#define CLOCK_SNTP_GUARD_S      86400LL
    /* A clock below this is not a time of day: widget_schedule_time_is_synced() and the widgets use the same limit. */
#define CLOCK_VALID_MIN_S       1000000LL

    typedef enum
    {
        CLOCK_SOURCE_NONE = 0,  /* no valid time */
        CLOCK_SOURCE_SNTP = 1,
        CLOCK_SOURCE_APP = 2
    } clock_source_t;

    /* What stays in RTC memory. `set_epoch` is the time the clock was set TO, in seconds, at the moment it was set: the
     * age is now - set_epoch, read on the clock itself, so it needs no other time base and survives a software restart. */
    typedef struct
    {
        uint32_t magic;
        uint32_t source;        /* clock_source_t, SNTP or APP */
        int64_t  set_epoch;
        uint32_t check;         /* of the three fields above */
    } clock_state_t;

    /* Writes a sealed state. */
    void clock_state_seal(clock_state_t *st, clock_source_t source, int64_t set_epoch);
    /* True when the state was sealed by clock_state_seal() and not damaged: RTC memory holds garbage after a power cut.
     * A state whose time is not one a clock can have (below CLOCK_VALID_MIN_S, from CLOCK_EPOCH_MAX on) is not valid. */
    bool clock_state_valid(const clock_state_t *st);

    /* What the board says about its clock. */
    typedef struct
    {
        clock_source_t source;
        bool           has_age;     /* false for NONE, and when the board cannot tell */
        int64_t        age_s;       /* >= 0 */
    } clock_view_t;

    /* clock_valid: the clock reads a time of day (CLOCK_VALID_MIN_S). st may be NULL or damaged.
     *  - no valid clock: NONE (a state that survived without the clock is ignored);
     *  - valid clock, valid state: its source, and the age (never negative: a clock moved back reads 0);
     *  - valid clock, no valid state (set before the firmware knew about sources, or the state was lost): SNTP, no age.
     *    SNTP is what has set the clock on every board so far; the app treats it as "a valid time" and the POST is accepted
     *    (no age, so no guard). */
    clock_view_t clock_view(bool clock_valid, const clock_state_t *st, int64_t now_epoch);

    /* A time the app gives. `epoch` is a double: the JSON number as parsed (a NaN or an infinity is out of range). */
    bool clock_epoch_in_range(double epoch);

    typedef enum
    {
        CLOCK_SET_APPLY = 0,
        CLOCK_SET_IGNORED_SNTP_RECENT,      /* SNTP set the clock less than CLOCK_SNTP_GUARD_S ago */
        CLOCK_SET_OUT_OF_RANGE
    } clock_set_decision_t;

    /* The rule of POST /api/system/config/time, on what clock_view() said before the request. */
    clock_set_decision_t clock_decide_app_set(const clock_view_t *now, double epoch);

    /* What the board says about its clock now: clock_view() plus the clock itself (epoch_s and epoch_ms, valid when the
     * source is not NONE). Built by clock_source_get(); the body of GET /api/system/config/time is written from it. */
    typedef struct
    {
        clock_source_t source;
        bool           has_age;
        int64_t        age_s;
        int64_t        epoch_s;
        int32_t        epoch_ms;
    } clock_info_t;

    /* The name of the source in the JSON ("none", "sntp", "app") and in the log. */
    const char *clock_source_name(clock_source_t source);

#ifdef __cplusplus
}
#endif

#endif
