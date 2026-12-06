#ifndef GOOGLE_CALENDAR_H
#define GOOGLE_CALENDAR_H

#include "esp_err.h"
#include "misc/lv_types.h"
#include "ical.h"
#include "calendar_feed.h"
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#define GOOGLE_CALENDAR_FILE_PATH "google_calendar.json"

/* Config keys of the template (api/schema, littlefs/template/google_calendar.json). ics_url is a secret. */
#define GCAL_CFG_ICS_URL        "ics_url"
#define GCAL_CFG_DAYS_AHEAD     "days_ahead"
#define GCAL_CFG_MAX_EVENTS     "max_events"

/* The child of the widget: what was read at the last successful update (kept when the next one fails) and the
 * container the drawing goes in. */
typedef struct google_calendar_s {
    ical_event_t    events[CAL_FEED_MAX_EVENTS];
    uint8_t         event_count;
    bool            have_data;          /* an update succeeded since the start */
    time_t          today_start;        /* local midnight of the day drawn: an event already on goes under that day */
    lv_obj_t       *container_content;
} google_calendar_t;

#ifdef __cplusplus
extern "C" {
#endif

    esp_err_t widget_google_calendar_draw(lv_obj_t *screen);
    esp_err_t widget_google_calendar_erase(void);
    esp_err_t widget_google_calendar_update(void);
    esp_err_t widget_google_calendar_update_data(void);

#ifdef __cplusplus
}
#endif

#endif
