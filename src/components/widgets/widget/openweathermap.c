#include "widget/openweathermap.h"
#include "weather_widget.h"
#include "widget.h"

/* Weather straight from OpenWeatherMap (One Call 3.0), with the API key of the user (setting `apikey`, secret).
 * Same drawing, same behaviour as `meteo`, which gets the same JSON from the proxy of EKOS. The key goes into the
 * request URL only: weather_build_url_owm() checks its form, nothing logs the URL. */

static weather_widget_t s_weather;      /* the child of the widget: lives as long as the firmware */

static weather_status_t build_url(widget_config_t *cfg, const weather_settings_t *s, char *url, size_t size)
{
    const char *key = widget_config_list_get_value(cfg, "apikey");
    if (key == NULL || key[0] == '\0')
        return WEATHER_ERR_NO_KEY;
    return weather_build_url_owm(url, size, s, key) > 0 ? WEATHER_OK : WEATHER_ERR_KEY;
}

static const weather_source_t SOURCE = { .name = "WIDGET_OPENWEATHERMAP", .build_url = build_url };

esp_err_t widget_openweathermap_draw(lv_obj_t *screen)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_OPENWEATHERMAP, &widget) != ESP_OK)
        return ESP_FAIL;
    return weather_widget_draw(&s_weather, widget, screen);
}

esp_err_t widget_openweathermap_erase(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_OPENWEATHERMAP, &widget) != ESP_OK)
        return ESP_FAIL;
    return weather_widget_erase(&s_weather, widget);
}

esp_err_t widget_openweathermap_update(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_OPENWEATHERMAP, &widget) != ESP_OK)
        return ESP_FAIL;
    return weather_widget_update(&s_weather, widget);
}

esp_err_t widget_openweathermap_update_data(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_OPENWEATHERMAP, &widget) != ESP_OK)
        return ESP_FAIL;
    return weather_widget_update_data(&s_weather, widget, &SOURCE);
}
