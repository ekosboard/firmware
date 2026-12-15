#ifndef APPLE_CALENDAR_H
#define APPLE_CALENDAR_H

#include "esp_err.h"
#include "misc/lv_types.h"

#define APPLE_CALENDAR_FILE_PATH "apple_calendar.json"

/* Config keys of the template (littlefs/template/apple_calendar.json): the account of a CalDAV server (an Apple calendar,
 * Nextcloud, Radicale...), then the same two settings as google_calendar. */
#define CFG_CALDAV_URL      "caldav_url"
#define CFG_USERNAME        "username"
#define CFG_ASP             "password_or_asp"
#define CFG_DAYS_AHEAD      "days_ahead"
#define CFG_MAX_EVENTS      "max_events"
#define CFG_VIEW            "view"          /* optional: "list" (default, and any other value) or "week" */

/* The child of the widget (widget->child) is a calendar_events_t (calendar_events.h), like google_calendar's: the same
 * events, the same drawing, the same states. The most events kept is CAL_FEED_MAX_EVENTS (calendar_feed.h), for both. */

#ifdef __cplusplus
extern "C" {
#endif

    esp_err_t widget_apple_calendar_draw(lv_obj_t *screen);
    esp_err_t widget_apple_calendar_erase(void);
    esp_err_t widget_apple_calendar_update(void);
    esp_err_t widget_apple_calendar_update_data(void);

#ifdef __cplusplus
}
#endif

#endif
