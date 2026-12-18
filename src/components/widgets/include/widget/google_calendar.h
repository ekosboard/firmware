#ifndef GOOGLE_CALENDAR_H
#define GOOGLE_CALENDAR_H

#include "esp_err.h"
#include "misc/lv_types.h"

#define GOOGLE_CALENDAR_FILE_PATH "google_calendar.json"

/* Config keys of the template (api/schema, littlefs/template/google_calendar.json). ics_url is a secret. */
#define GCAL_CFG_ICS_URL        "ics_url"
#define GCAL_CFG_DAYS_AHEAD     "days_ahead"
#define GCAL_CFG_MAX_EVENTS     "max_events"
#define GCAL_CFG_VIEW           "view"          /* optional: "list" (default, and any other value) or "week" */

/* The child of the widget (widget->child) is a calendar_events_t (calendar_events.h): the events of the last successful update
 * (kept when the next one fails) and the container the drawing goes in. */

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
