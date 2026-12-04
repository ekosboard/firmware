#include "widget/meteo.h"
#include "weather_widget.h"
#include "widget.h"

/* Weather through the proxy of EKOS: no key on the board. The proxy answers the same JSON as One Call 3.0 of
 * OpenWeatherMap (see weather_data.h for the request). Everything else, the drawing included, is shared with
 * `openweathermap` (widget_utils/weather_*.c). The address of the proxy is CONFIG_METEO_PROXY_URL. */

static weather_widget_t s_weather;      /* the child of the widget: lives as long as the firmware */

static weather_status_t build_url(widget_config_t *cfg, const weather_settings_t *s, char *url, size_t size)
{
    (void)cfg;
    return weather_build_url_proxy(url, size, CONFIG_METEO_PROXY_URL, s) > 0 ? WEATHER_OK : WEATHER_ERR_SERVER;
}

static const weather_source_t SOURCE = { .name = "WIDGET_METEO", .build_url = build_url };

esp_err_t widget_meteo_draw(lv_obj_t *screen)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_METEO, &widget) != ESP_OK)
        return ESP_FAIL;
    return weather_widget_draw(&s_weather, widget, screen);
}

esp_err_t widget_meteo_erase(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_METEO, &widget) != ESP_OK)
        return ESP_FAIL;
    return weather_widget_erase(&s_weather, widget);
}

esp_err_t widget_meteo_update(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_METEO, &widget) != ESP_OK)
        return ESP_FAIL;
    return weather_widget_update(&s_weather, widget);
}

esp_err_t widget_meteo_update_data(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_METEO, &widget) != ESP_OK)
        return ESP_FAIL;
    return weather_widget_update_data(&s_weather, widget, &SOURCE);
}
