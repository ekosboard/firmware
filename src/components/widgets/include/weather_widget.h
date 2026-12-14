#ifndef WEATHER_WIDGET_H
#define WEATHER_WIDGET_H

/* What the two weather widgets (`meteo`, `openweathermap`) have in common: reading the settings, the request, the
 * data kept between two displays, the state shown when there is no data, and the four widget functions. A widget
 * is a .c of a few lines that gives the source of its data (weather_source_t) and calls these. The figures come
 * from weather_data.h, the drawing is weather_view.h. */

#include "esp_err.h"
#include "widget.h"
#include "weather_data.h"
#include "weather_view.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The `child` of a weather widget. It lives as long as the firmware (a static of the widget's .c), so the last
 * data survive an erase and a draw (a screen change): they are shown again at once, if they are still young. */
typedef struct {
    weather_view_t      view;
    weather_data_t      data;           /* the last good reply; data.valid false until there is one */
} weather_widget_t;

typedef struct {
    const char *name;                   /* widget_type, for the log */
    /* Writes the URL of the request in url[size] from the settings (the place and units are already checked in s).
     * WEATHER_OK, or why there is no request to make (no key, ...). Must never log the URL. */
    weather_status_t (*build_url)(widget_config_t *cfg, const weather_settings_t *s, char *url, size_t size);
} weather_source_t;

esp_err_t weather_widget_draw(weather_widget_t *w, widget_t *widget, lv_obj_t *screen);
esp_err_t weather_widget_erase(weather_widget_t *w, widget_t *widget);
esp_err_t weather_widget_update(weather_widget_t *w, widget_t *widget);
/* Called with the LVGL lock held (the update manager and the refresh task do): makes the request, which takes
 * seconds, then draws. ESP_OK when new data were drawn; ESP_FAIL otherwise (the reason is in the log, and what was
 * on the panel stays as it was while it is young enough). */
esp_err_t weather_widget_update_data(weather_widget_t *w, widget_t *widget, const weather_source_t *source);

#ifdef __cplusplus
}
#endif

#endif
