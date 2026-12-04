#ifndef TIMEZONE_POSIX_H
#define TIMEZONE_POSIX_H

/* The timezone of the board, without ESP-IDF: what is accepted, what is the default.
 *
 * The board keeps two strings (nvs/nvs_timezone.c, API: /api/system/config/timezone):
 *   posix_tz  the zone as the C library reads it from the TZ variable ("CET-1CEST,M3.5.0,M10.5.0/3"). The only
 *             one the firmware uses.
 *   iana_tz   an optional label for the app ("Europe/Paris"). Never parsed, never used for the time.
 *
 * Why a checker of our own: tzset() never fails. This IDF uses picolibc (CONFIG_LIBC_PICOLIBC), whose tzset()
 * turns any string it cannot read into GMT with no error, ignores whatever follows a valid prefix, and answers
 * the US rules to a DST name without rules. "Europe/Paris" therefore gives UTC. tz_posix_check() accepts only a
 * string that the library reads to the end, as written: a strict subset of the POSIX grammar.
 *
 *   zone    = name offset [ name [ offset ] "," rule "," rule ]
 *   name    = 3 to 6 letters, or "<" 3 to 6 of [A-Za-z0-9+-] ">"
 *   offset  = [ "+" | "-" ] hh [ ":" mm [ ":" ss ] ]     hh 0 to 24, mm and ss 0 to 59; POSIX sign: west is positive
 *   rule    = "M" m "." w "." d [ "/" time ] | "J" n [ "/" time ] | n [ "/" time ]
 *             m 1-12, w 1-5, d 0-6, n 1-365 (J) or 0-365, time = hh [ ":" mm [ ":" ss ] ] with hh 0 to 24, no sign
 *
 * A DST name MUST be followed by its rules (the library would assume the US ones). A negative rule time
 * ("M3.5.0/-1", Greenland) is not accepted: not checked on the board.
 */

#include <stdbool.h>
#include <stddef.h>

#define TZ_POSIX_MAX_LEN    63      /* bytes, without the terminator */
#define TZ_IANA_MAX_LEN     40

#define TZ_DEFAULT_POSIX    "CET-1CEST,M3.5.0,M10.5.0/3"
#define TZ_DEFAULT_IANA     "Europe/Paris"

typedef enum {
    TZ_OK = 0,
    TZ_ERR_EMPTY,       /* not a string, or empty */
    TZ_ERR_TOO_LONG,    /* more than TZ_POSIX_MAX_LEN bytes */
    TZ_ERR_CHARS,       /* a character that no POSIX zone holds */
    TZ_ERR_SYNTAX,      /* not a zone the C library reads as written */
    TZ_ERR_IANA,        /* the label (iana_tz) is not acceptable; not returned by tz_posix_check() */
} tz_check_t;

typedef struct {
    int     utc_offset_s;   /* standard time, seconds EAST of UTC (the string says the opposite: "CET-1" is +3600) */
    bool    has_dst;
} tz_posix_info_t;

#ifdef __cplusplus
extern "C" {
#endif

    /* info may be NULL. */
    tz_check_t      tz_posix_check(const char *s, tz_posix_info_t *info);

    /* A label for the app: 1 to TZ_IANA_MAX_LEN of A-Z a-z 0-9 _ + - / (no leading or trailing "/", no "//"). */
    bool            tz_iana_check(const char *s);

    /* Short text for the HTTP answer and the log. */
    const char     *tz_check_str(tz_check_t r);

#ifdef __cplusplus
}
#endif

#endif
