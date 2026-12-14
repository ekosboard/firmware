#include "weather_widget.h"
#include "widget_frame.h"
#include "HTTPS_request.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define URL_MAX     400     /* the proxy address is at most about 200 characters, the OpenWeatherMap one about 190 */

/* ---------------------------------------------------------------------------------------------------------------
 * Settings
 * ------------------------------------------------------------------------------------------------------------- */

/* The place is required. The units and the view fall back to their default with a line in the log, as the settings
 * form of the app does not check them. What the user typed is never copied to the log, except those two short
 * words, cut. */
static weather_status_t read_settings(widget_t *widget, const char *tag, weather_settings_t *s)
{
    /* tag NULL: read quietly (the drawing reads them too, and one line per update is enough). */
    memset(s, 0, sizeof(*s));
    widget_config_t *cfg = widget->config;

    if (!weather_parse_coord(widget_config_list_get_value(cfg, "lat"), -90.0, 90.0, &s->lat) ||
            !weather_parse_coord(widget_config_list_get_value(cfg, "lon"), -180.0, 180.0, &s->lon))
        return WEATHER_ERR_LOCATION;

    const char *units = widget_config_list_get_value(cfg, "units");
    if (!weather_parse_units(units, &s->units) && tag != NULL && units != NULL && units[0] != '\0')
        ESP_LOGW(tag, "setting units '%.10s' is not metric or imperial: metric used", units);

    const char *view = widget_config_list_get_value(cfg, "view");
    if (!weather_parse_view(view, &s->view) && tag != NULL && view != NULL && view[0] != '\0')
        ESP_LOGW(tag, "setting view '%.10s' is not today, tomorrow or week: today used", view);

    return WEATHER_OK;
}

static bool same_place(const weather_data_t *d, const weather_settings_t *s)
{
    return d->units == s->units && fabs(d->lat - s->lat) < 1e-6 && fabs(d->lon - s->lon) < 1e-6;
}

/* ---------------------------------------------------------------------------------------------------------------
 * What is drawn
 * ------------------------------------------------------------------------------------------------------------- */

/* The rule of "never show an old value as if it were fresh":
 *  - the data are shown only for the place and units of the settings now, and only while younger than
 *    WEATHER_MAX_AGE_S (the age is the time of the observation in the reply, against the clock); otherwise the
 *    panel says "No data";
 *  - a failed update leaves the last data as they are (design: "keep the last data and their time"), and the time at
 *    the top right of the panel is the time of those data, so a frame that stays on the e-paper for hours (the
 *    board sleeps and the Wi-Fi is down: no attempt is made then, so nothing redraws it) says how old it is. */
static void render(weather_widget_t *w, widget_t *widget)
{
    weather_settings_t s;
    weather_view_model_t m = {
        .kind = WEATHER_VIEW_TODAY,
        .data = NULL,
        .width = widget->width,
        .height = widget->height,
    };

    if (read_settings(widget, NULL, &s) == WEATHER_OK)
    {
        m.kind = s.view;
        if (w->data.valid && same_place(&w->data, &s))
        {
            int64_t age = weather_data_age_s(&w->data, time(NULL));
            if (age >= 0 && age <= WEATHER_MAX_AGE_S)
                m.data = &w->data;
        }
    }

    weather_view_render(&w->view, &m);
}

/* ---------------------------------------------------------------------------------------------------------------
 * The four widget functions
 * ------------------------------------------------------------------------------------------------------------- */

esp_err_t weather_widget_draw(weather_widget_t *w, widget_t *widget, lv_obj_t *screen)
{
    weather_view_create(&w->view, screen, widget->pos_x, widget->pos_y, widget->width, widget->height);
    widget->lv_obj = w->view.root;
    widget->child = w;
    widget_frame_apply(widget->lv_obj, widget->width, widget->height);   /* bottom and right frame, inside the box */
    render(w, widget);
    return ESP_OK;
}

esp_err_t weather_widget_erase(weather_widget_t *w, widget_t *widget)
{
    if (widget->lv_obj != NULL)
        lv_obj_delete(widget->lv_obj);
    widget->lv_obj = NULL;
    widget->child = NULL;
    memset(&w->view, 0, sizeof(w->view));
    return ESP_OK;
}

esp_err_t weather_widget_update(weather_widget_t *w, widget_t *widget)
{
    if (widget->lv_obj == NULL || widget->child == NULL)
        return ESP_OK;                  /* never drawn: nothing to move */

    lv_obj_set_size(widget->lv_obj, widget->width, widget->height);
    lv_obj_set_pos(widget->lv_obj, widget->pos_x, widget->pos_y);
    widget_frame_apply(widget->lv_obj, widget->width, widget->height);   /* the size may have crossed the limit */
    render(w, widget);                  /* the layout depends on the size, the view on the settings */
    return ESP_OK;
}

static void log_memory(const char *tag, const char *when)
{
    ESP_LOGI(tag, "%s: free heap %u, lowest ever %u, largest internal block %u, task stack never below %u bytes free",
            when, (unsigned)esp_get_free_heap_size(), (unsigned)esp_get_minimum_free_heap_size(),
            (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
            (unsigned)uxTaskGetStackHighWaterMark(NULL));
}

static weather_status_t status_from_error(esp_err_t err)
{
    switch (err)
    {
        case ESP_ERR_INVALID_SIZE:
        case ESP_ERR_INVALID_RESPONSE:  return WEATHER_ERR_REPLY;
        case ESP_ERR_NO_MEM:            return WEATHER_ERR_MEMORY;
        default:                        return WEATHER_ERR_NETWORK;
    }
}

esp_err_t weather_widget_update_data(weather_widget_t *w, widget_t *widget, const weather_source_t *source)
{
    const char *tag = source->name;

    /* Never drawn, or erased since the job was made: no panel to draw on. */
    if (w == NULL || widget->lv_obj == NULL || widget->child != w)
        return ESP_FAIL;

    weather_settings_t s;
    weather_status_t status = read_settings(widget, tag, &s);
    char *url = NULL;
    char *body = NULL;

    if (status == WEATHER_OK)
    {
        url = malloc(URL_MAX);
        status = (url == NULL) ? WEATHER_ERR_MEMORY : source->build_url(widget->config, &s, url, URL_MAX);
    }

    if (status == WEATHER_OK)
    {
        int http = -1, len = 0;
        log_memory(tag, "before the request");
        esp_err_t err = https_get_limited(url, WEATHER_REPLY_MAX, &body, &http, &len);
        free(url);                      /* it may carry the key */
        url = NULL;

        if (err != ESP_OK)
        {
            status = status_from_error(err);
            ESP_LOGW(tag, "request failed: %s (http status %d)", esp_err_to_name(err), http);
        }
        else if (http < 200 || http >= 300)
        {
            status = weather_status_from_http(http);
            ESP_LOGW(tag, "the service answered http status %d", http);
        }
        else
        {
            log_memory(tag, "reply received");
            status = weather_parse_onecall(body, (size_t)len, s.units, &w->data);
            if (status == WEATHER_OK)
            {
                w->data.lat = s.lat;
                w->data.lon = s.lon;
                ESP_LOGI(tag, "reply of %d bytes: %u days, current %d, units %s", len, (unsigned)w->data.day_count,
                        (int)w->data.now.temp, s.units == WEATHER_UNITS_IMPERIAL ? "imperial" : "metric");
                log_memory(tag, "reply parsed");
            }
            else
                ESP_LOGW(tag, "the reply of %d bytes is not a usable One Call reply (%s)", len, weather_status_text(status));
        }
    }
    else if (status != WEATHER_ERR_MEMORY)
        ESP_LOGW(tag, "no request: %s", weather_status_text(status));

    free(url);
    free(body);

    render(w, widget);
    return status == WEATHER_OK ? ESP_OK : ESP_FAIL;
}
