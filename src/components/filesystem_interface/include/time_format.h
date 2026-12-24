#ifndef TIME_FORMAT_H
#define TIME_FORMAT_H

/* How the board writes a time of day, 24 hours or 12 hours with AM/PM (API 0.9.0, /api/system/config/time-format).
 *
 * Pure logic, no ESP-IDF call: gcc on the host tests it (tests/host/run.sh). The NVS side is time_format_store.h, the
 * route is HTTP_server/api/system/config/cfg_time_format.c. This file is the ONE place that decides how an hour and a
 * minute become text: every widget and screen that shows a time of day calls it, none formats `%02d:%02d` itself.
 *
 * What it is NOT: the `HH:MM` of `update_schedule` and of the screen schedule (API, files, logs) stay on 24 hours
 * whatever the setting; they are written by widget_schedule_format_time() and never come here.
 *
 * Text produced (the hour and the minute must be in range, else an empty string and false, never a made-up time):
 *   24h  "14:05", "00:30", "09:05"           two digits for the hour, as the firmware always did
 *   12h  "2:05 PM", "12:30 AM", "9:05 AM"    no leading zero; 00:xx is 12:xx AM, 12:xx is 12:xx PM, never 0:xx
 * The space between the time and AM/PM is U+00A0 (no-break space, UTF-8 C2 A0): a label that wraps at a space would
 * put PM on a line of its own. U+00A0 is in the range of every Roboto font of the firmware (a glyph a font lacks
 * hangs the LVGL task, see "Font fallback" in the notes), so the text only holds the characters 0-9 : A M P and
 * U+00A0. The compact form "9:05a" / "9:05p" is for places too narrow for the full one. */

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TIME_FORMAT_24H = 0,            /* the default: must stay 0 */
    TIME_FORMAT_12H,
} time_format_t;

/* The strings of the API (`time_format`). */
#define TIME_FORMAT_STR_24H     "24h"
#define TIME_FORMAT_STR_12H     "12h"

/* Room for any text of this file: "12:00" + U+00A0 + "AM" is 9 bytes, plus the NUL. */
#define TIME_FORMAT_BUF         12

/* The value of the NVS or of a request body: exactly "24h" or "12h". Anything else (NULL, empty, another case, a
 * value a later firmware may add) is refused: false, *out untouched. */
bool            time_format_parse(const char *s, time_format_t *out);

const char     *time_format_str(time_format_t f);

/* What a stored string reads as: NULL (no key), unknown or damaged = TIME_FORMAT_24H. */
time_format_t   time_format_from_stored(const char *s);

/* ------------------------------------------------------------------------- the format in force */

/* The format the board uses now. Kept in RAM (a plain atomic), so a draw never reads the NVS: loaded from the NVS at
 * start and changed by the route (time_format_store.h). 24h until something sets it, which is also what the host
 * tests of the widgets get. Safe from any task. */
time_format_t   time_format_current(void);
void            time_format_set_current(time_format_t f);

/* ------------------------------------------------------------------------- text */

/* The whole time: "14:05" or "2:05 PM". True and the text in `out` when hour is 0..23 and minute is 0..59; else false
 * and `out` is "". `out` of n bytes always ends with a NUL (a buffer under TIME_FORMAT_BUF may cut the text; n 0:
 * nothing is written). */
bool            time_format_hm(char *out, size_t n, int hour, int minute, time_format_t f);

/* The same, in two pieces for a widget that draws the AM/PM apart: `digits` "14:05" or "2:05", `suffix` "" (24h) or
 * "AM" / "PM". Either buffer may be NULL. False (both ""): hour or minute out of range. */
bool            time_format_hm_parts(char *digits, size_t dn, char *suffix, size_t sn, int hour, int minute, time_format_t f);

/* The compact form for a narrow place: "14:05" in 24h, "2:05p" / "12:30a" in 12h. */
bool            time_format_hm_compact(char *out, size_t n, int hour, int minute, time_format_t f);

#ifdef __cplusplus
}
#endif

#endif
