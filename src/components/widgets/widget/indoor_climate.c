#include "widget/indoor_climate.h"
#include "climate_model.h"
#include "air_quality.h"
#include "data_provider.h"
#include "provider_manager.h"
#include "widget.h"
#include "widget_schedule.h"
#include "widget_autogen.h"
#include "font.h"
#include "icons.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

/*
 * Indoor climate widget: temperature, humidity, pressure and a relative air level from the sensor on the
 * board. Layout and positions follow the design (design/SPEC.md 8.2, design/round4/elements.json): three
 * classes (S 200x160, M 400x240, L 400x320 with the air band, which needs a gas channel), the largest one
 * whose reference size fits in the box; everything is anchored to the top-left corner of the widget (the
 * right-hand items to the right edge), nothing is scaled. No setting: metric units only.
 *
 * Two halves, so that the look can change without touching the logic:
 *   - DATA   : climate_model.c (what to show, as strings), air_quality.c (the relative air level), the
 *              sensor and the system time, in climate_refresh();
 *   - DRAWING: climate_build() (objects), climate_apply() (class, positions, fonts, strings). Nothing else
 *              in this file knows how the widget looks.
 *
 * The sensor is "the one that is there": the providers of SOURCES, in that order, the first that answers.
 * It needs no network. Without a sensor, or when a reading fails or is not plausible, every value shows the
 * dashes and the corner says "No data", never a made-up value.
 */

static const char *TAG = "WIDGET_INDOOR_CLIMATE";

/* Providers tried in this order, and whether each has a gas channel. */
static const char *const SOURCES[] = { "bme690", "bme680", "bme280" };
static const bool SOURCE_HAS_GAS[] = { true, true, false };
#define SOURCE_COUNT            (sizeof(SOURCES) / sizeof(SOURCES[0]))

/* ───────────────────────── DRAWING ───────────────────────── */

#define DEGREE_C                "\xC2\xB0" "C"
/* The time in the corner is the one the screen will show once the e-paper refresh is over (it ends about 1 s
 * after the update call, measured on the board; same reasoning as WIDGET_ALIGN_DISPLAY_AHEAD_MS of the clock). */
#define CLIMATE_DISPLAY_AHEAD_S 2

#define RIGHT_INSET             16      /* the time of the measurement */
#define RIGHT_INSET_NODATA      14      /* "No data" in its place (design: x 323, width 63) */

static void ic_set_text(lv_obj_t *label, const char *text)
{
    if (strcmp(lv_label_get_text(label), text) != 0)
        lv_label_set_text(label, text);
}

static void ic_set_hidden(lv_obj_t *obj, bool hidden)
{
    if (hidden)
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

/* x is the left edge, or the distance from the right edge of the box when from_right. */
static void ic_place(lv_obj_t *label, const lv_font_t *font, bool from_right, int32_t x, int32_t y)
{
    lv_obj_set_style_text_font(label, font, LV_PART_MAIN | LV_STATE_DEFAULT);
    if (from_right)
        lv_obj_align(label, LV_ALIGN_TOP_RIGHT, -x, y);
    else
        lv_obj_align(label, LV_ALIGN_TOP_LEFT, x, y);
}

static int32_t ic_text_width(const lv_font_t *font, const char *text)
{
    lv_point_t size;
    lv_text_get_size(&size, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x;
}

/* A unit after its value: x = right edge of the value + gap. */
static void ic_place_unit(lv_obj_t *unit, const char *unit_text, const lv_font_t *unit_font,
                          const lv_font_t *value_font, const char *value_text, int32_t value_x, int32_t gap, int32_t y)
{
    ic_set_text(unit, unit_text);
    ic_place(unit, unit_font, false, value_x + ic_text_width(value_font, value_text) + gap, y);
}

static lv_obj_t *ic_new_label(lv_obj_t *parent)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, "");
    return label;
}

static lv_obj_t *ic_new_bar(lv_obj_t *parent)
{
    lv_obj_t *bar = lv_obj_create(parent);
    lv_obj_remove_style_all(bar);
    lv_obj_set_style_bg_color(bar, lv_color_black(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    return bar;
}

static void ic_build(lv_obj_t *screen, widget_t *widget, indoor_climate_t *c)
{
    memset(c, 0, sizeof(*c));

    widget->lv_obj = lv_obj_create(screen);
    widget->child = c;

    /* a plain box: no border, no radius, no padding, not scrollable, transparent (design, common rules) */
    lv_obj_remove_style_all(widget->lv_obj);
    lv_obj_remove_flag(widget->lv_obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(widget->lv_obj, widget->pos_x, widget->pos_y);
    lv_obj_set_size(widget->lv_obj, widget->width, widget->height);
    lv_obj_set_style_text_color(widget->lv_obj, lv_color_black(), LV_PART_MAIN | LV_STATE_DEFAULT);

    c->icon = ic_new_label(widget->lv_obj);
    lv_obj_set_style_text_font(c->icon, &symbol_nerdfont_22, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_label_set_text(c->icon, ICON_HOME_HOME_THERMOMETER);
    lv_obj_align(c->icon, LV_ALIGN_TOP_LEFT, 16, 15);

    c->title = ic_new_label(widget->lv_obj);
    lv_label_set_text(c->title, "INDOOR");
    ic_place(c->title, &roboto_bold_18, false, 47, 15);

    c->rule = ic_new_bar(widget->lv_obj);
    c->updated = ic_new_label(widget->lv_obj);
    c->temp = ic_new_label(widget->lv_obj);
    c->temp_unit = ic_new_label(widget->lv_obj);
    c->nodata = ic_new_label(widget->lv_obj);
    c->hum_label = ic_new_label(widget->lv_obj);
    c->press_label = ic_new_label(widget->lv_obj);
    c->hum = ic_new_label(widget->lv_obj);
    c->hum_unit = ic_new_label(widget->lv_obj);
    c->press = ic_new_label(widget->lv_obj);
    c->press_unit = ic_new_label(widget->lv_obj);
    c->air_rule = ic_new_bar(widget->lv_obj);
    c->air_label = ic_new_label(widget->lv_obj);
    c->air_word = ic_new_label(widget->lv_obj);
    for (int i = 0; i < 4; i++)
    {
        c->air_seg[i] = ic_new_bar(widget->lv_obj);
        lv_obj_set_style_border_color(c->air_seg[i], lv_color_black(), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_border_opa(c->air_seg[i], LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_size(c->air_seg[i], 86, 12);
    }

    ic_set_text(c->hum_label, "Humidity");
    ic_set_text(c->press_label, "Pressure");
    ic_set_text(c->air_label, "Air quality");
}

/* Class, positions, fonts, strings. Under the LVGL lock. */
static void ic_apply(widget_t *widget, indoor_climate_t *c, const climate_view_t *v, bool has_gas)
{
    climate_class_t cls = climate_model_class(widget->width, widget->height, has_gas);
    bool big = (cls != CLIMATE_CLASS_S);
    bool band = (cls == CLIMATE_CLASS_L);

    lv_obj_set_size(c->rule, widget->width - 32, 2);                    /* 16 px from the left and right edges */
    lv_obj_align(c->rule, LV_ALIGN_TOP_LEFT, 16, 44);

    /* corner: the time of the measurement, "No data" instead when there is no reading (class S: below) */
    ic_set_text(c->updated, v->time);
    ic_place(c->updated, &roboto_reg_18, true, v->valid ? RIGHT_INSET : RIGHT_INSET_NODATA, 15);
    ic_set_hidden(c->updated, v->time[0] == '\0' || (!big && !v->valid));

    ic_set_text(c->temp, v->temperature);
    ic_set_hidden(c->temp_unit, !v->valid);
    ic_set_hidden(c->nodata, big || v->valid);

    ic_set_hidden(c->hum_label, !big);
    ic_set_hidden(c->press_label, !big);
    ic_set_hidden(c->hum_unit, !big || !v->valid);
    ic_set_hidden(c->press_unit, !big || !v->valid);
    ic_set_hidden(c->hum, !big && !v->valid);
    ic_set_hidden(c->press, !big && !v->valid);

    ic_set_hidden(c->air_rule, !band);
    ic_set_hidden(c->air_label, !band);
    ic_set_hidden(c->air_word, !band);
    for (int i = 0; i < 4; i++)
        ic_set_hidden(c->air_seg[i], !band);

    if (!big)
    {
        /* S: one big value, one line under it */
        ic_place(c->temp, &roboto_bold_64, false, 13, 45);
        if (v->valid)
        {
            ic_place_unit(c->temp_unit, DEGREE_C, &roboto_reg_28, &roboto_bold_64, v->temperature, 13, 6, 53);

            char text[16];
            snprintf(text, sizeof(text), "%s %%", v->humidity);
            ic_set_text(c->hum, text);
            ic_place(c->hum, &roboto_reg_18, false, 15, 124);
            snprintf(text, sizeof(text), "%s hPa", v->pressure);
            ic_set_text(c->press, text);
            ic_place(c->press, &roboto_reg_18, true, 14, 124);
        }
        else
        {
            ic_set_text(c->nodata, CLIMATE_NODATA);
            ic_place(c->nodata, &roboto_reg_18, false, 15, 124);
        }
        return;
    }

    /* M and L: three measures */
    ic_place(c->temp, &roboto_bold_96, false, 12, 41);
    if (v->valid)
        ic_place_unit(c->temp_unit, DEGREE_C, &roboto_reg_48, &roboto_bold_96, v->temperature, 12, 8, 52);

    ic_place(c->hum_label, &roboto_reg_18, false, 15, 155);
    ic_place(c->press_label, &roboto_reg_18, false, 207, 155);

    ic_set_text(c->hum, v->humidity);
    ic_place(c->hum, &roboto_bold_48, false, 14, 174);
    ic_set_text(c->press, v->pressure);
    ic_place(c->press, &roboto_bold_48, false, 206, 174);
    if (v->valid)
    {
        ic_place_unit(c->hum_unit, "%", &roboto_reg_28, &roboto_bold_48, v->humidity, 14, 6, 194);
        ic_place_unit(c->press_unit, "hPa", &roboto_reg_22, &roboto_bold_48, v->pressure, 206, 6, 199);
    }

    if (band)
    {
        lv_obj_set_size(c->air_rule, widget->width - 32, 2);
        lv_obj_align(c->air_rule, LV_ALIGN_TOP_LEFT, 16, 240);
        ic_place(c->air_label, &roboto_reg_18, false, 16, 257);
        ic_set_text(c->air_word, v->air_word);
        ic_place(c->air_word, &roboto_bold_22, true, 15, 255);
        for (int i = 0; i < 4; i++)
        {
            bool filled = (i < v->air_level);
            lv_obj_align(c->air_seg[i], LV_ALIGN_TOP_LEFT, 16 + 94 * i, 290);
            lv_obj_set_style_bg_opa(c->air_seg[i], filled ? LV_OPA_COVER : LV_OPA_TRANSP, LV_PART_MAIN | LV_STATE_DEFAULT);
            lv_obj_set_style_border_width(c->air_seg[i], filled ? 0 : 2, LV_PART_MAIN | LV_STATE_DEFAULT);
        }
    }
}

/* ───────────────────────── DATA ───────────────────────── */

/* The sensor: the first provider of SOURCES that gives a reading. CLIMATE_NO_SENSOR when none is there (not
 * compiled in, or no chip answered at boot); CLIMATE_SENSOR_ERROR when one is there but did not give a
 * reading. *has_gas tells whether the chosen sensor has a gas channel; *gas is 0 when the gas value is not
 * valid. */
static climate_state_t ic_read_sensor(float *t, float *h, float *p, float *gas, bool *has_gas, const char **source)
{
    climate_state_t result = CLIMATE_NO_SENSOR;
    *has_gas = false;
    *gas = 0.0f;
    *source = NULL;

    for (size_t i = 0; i < SOURCE_COUNT; i++)
    {
        provider_status_t status;
        if (provider_get_status(SOURCES[i], &status) != ESP_OK)
            continue;                                   /* not compiled in */
        if (status == PROVIDER_STATUS_ERROR_INIT || status == PROVIDER_STATUS_UNAVAILABLE)
            continue;                                   /* no chip answered at boot */

        *has_gas = SOURCE_HAS_GAS[i];
        *source = SOURCES[i];
        result = CLIMATE_SENSOR_ERROR;

        const provider_data_t *data = NULL;
        if (provider_get(SOURCES[i], &data) != ESP_OK || data == NULL || data->status != PROVIDER_STATUS_OK)
            return result;
        if (provider_data_get_float(data, "temperature", t) != ESP_OK ||
                provider_data_get_float(data, "humidity", h) != ESP_OK ||
                provider_data_get_float(data, "pressure", p) != ESP_OK)
            return result;
        if (SOURCE_HAS_GAS[i] && provider_data_get_float(data, "gas_resistance", gas) != ESP_OK)
            *gas = 0.0f;
        return CLIMATE_OK;
    }
    return result;
}

/* ── relative air level: state kept in RAM (it survives light sleep) and its baseline in NVS (it survives a
 *    reset), see air_quality.h ── */

#define AIR_NVS_NAMESPACE       "air_rel"
#define AIR_NVS_KEY             "state"
#define AIR_NVS_VERSION         1

typedef struct {
    uint32_t    version;
    float       baseline_ohm;
    uint32_t    span_s;
} air_blob_t;

static air_state_t  s_air;
static bool         s_air_started;
static float        s_air_saved_baseline;
static uint32_t     s_air_saved_span;
static int64_t      s_air_last_us;

static void air_load(void)
{
    air_blob_t blob = { 0 };
    size_t size = sizeof(blob);
    nvs_handle_t handle;
    if (nvs_open(AIR_NVS_NAMESPACE, NVS_READONLY, &handle) == ESP_OK)
    {
        if (nvs_get_blob(handle, AIR_NVS_KEY, &blob, &size) != ESP_OK || size != sizeof(blob) || blob.version != AIR_NVS_VERSION)
            memset(&blob, 0, sizeof(blob));
        nvs_close(handle);
    }
    air_relative_init(&s_air, blob.baseline_ohm, blob.span_s);
    s_air_saved_baseline = s_air.baseline_ohm;
    s_air_saved_span = s_air.baseline_span_s;
    s_air_started = true;
    ESP_LOGI(TAG, "air (relative): baseline from NVS %.0f ohm, %u s of observation", s_air.baseline_ohm,
            (unsigned)s_air.baseline_span_s);
}

static void air_save_if_needed(void)
{
    if (!air_relative_should_save(&s_air, s_air_saved_baseline, s_air_saved_span))
        return;

    air_blob_t blob = { .version = AIR_NVS_VERSION, .baseline_ohm = s_air.baseline_ohm, .span_s = s_air.baseline_span_s };
    nvs_handle_t handle;
    if (nvs_open(AIR_NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK)
        return;
    if (nvs_set_blob(handle, AIR_NVS_KEY, &blob, sizeof(blob)) == ESP_OK && nvs_commit(handle) == ESP_OK)
    {
        s_air_saved_baseline = blob.baseline_ohm;
        s_air_saved_span = blob.span_s;
    }
    nvs_close(handle);
}

static air_level_t air_feed(float gas_ohm)
{
    if (!s_air_started)
        air_load();
    if (!(gas_ohm > 0.0f))
        return AIR_NOT_READY;

    int64_t now_us = esp_timer_get_time();
    int64_t dt_s = (s_air_last_us != 0) ? (now_us - s_air_last_us) / 1000000 : 0;
    if (dt_s < 0 || dt_s > 86400)
        dt_s = 0;                                       /* a clock step: do not count it */
    s_air_last_us = now_us;

    air_level_t level = air_relative_update(&s_air, gas_ohm, (uint32_t)dt_s);
    air_save_if_needed();

    /* The numbers needed to measure the warm-up and to calibrate the cuts on the board. */
    ESP_LOGI(TAG, "air (relative): gas %.0f ohm, baseline %.0f ohm (ratio %.2f), reading %u since power-up, warm-up %u s, "
            "baseline span %u s, level %d", gas_ohm, s_air.baseline_ohm, gas_ohm / s_air.baseline_ohm,
            (unsigned)s_air.samples, (unsigned)s_air.warmup_s, (unsigned)s_air.baseline_span_s, (int)level);
    return level;
}

/* Reads the sensor and the system time, then shows them. Under the LVGL lock, widget drawn. */
static esp_err_t ic_refresh(widget_t *widget, indoor_climate_t *c)
{
    float t = 0.0f, h = 0.0f, p = 0.0f, gas = 0.0f;
    bool has_gas = false;
    const char *source = NULL;
    climate_state_t state = ic_read_sensor(&t, &h, &p, &gas, &has_gas, &source);

    air_level_t air = (state == CLIMATE_OK && has_gas) ? air_feed(gas) : AIR_NOT_READY;

    bool time_valid = widget_schedule_time_is_synced();
    struct timeval tv;
    gettimeofday(&tv, NULL);
    time_t now = tv.tv_sec + CLIMATE_DISPLAY_AHEAD_S;       /* the screen shows the reading about 1 s after this call */
    struct tm local;
    localtime_r(&now, &local);

    climate_view_t view;
    climate_model_build(&view, state, t, h, p, time_valid, &local, air);

    ic_apply(widget, c, &view, has_gas);

    if (!view.valid)
        ESP_LOGW(TAG, "%s: showing \"no data\"", view.status);
    else
        ESP_LOGI(TAG, "showing %s C, %s %%, %s hPa from \"%s\"", view.temperature, view.humidity, view.pressure, source);

    return view.valid ? ESP_OK : ESP_ERR_INVALID_STATE;
}

/* ───────────────────────── WIDGET API ───────────────────────── */

esp_err_t widget_indoor_climate_draw(lv_obj_t *screen)
{
    static indoor_climate_t s_child;

    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_INDOOR_CLIMATE, &widget) != ESP_OK)
        return ESP_FAIL;

    ic_build(screen, widget, &s_child);
    ic_refresh(widget, &s_child);       /* the first image already shows the reading (or "no data") */
    return ESP_OK;
}

esp_err_t widget_indoor_climate_erase(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_INDOOR_CLIMATE, &widget) != ESP_OK)
        return ESP_FAIL;

    if (widget->lv_obj != NULL)
        lv_obj_delete(widget->lv_obj);
    widget->lv_obj = NULL;
    widget->child = NULL;
    return ESP_OK;
}

esp_err_t widget_indoor_climate_update(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_INDOOR_CLIMATE, &widget) != ESP_OK)
        return ESP_FAIL;
    if (widget->lv_obj == NULL || widget->child == NULL)
        return ESP_FAIL;

    lv_obj_set_size(widget->lv_obj, widget->width, widget->height);
    lv_obj_set_pos(widget->lv_obj, widget->pos_x, widget->pos_y);
    ic_refresh(widget, (indoor_climate_t *)widget->child);      /* new size */
    return ESP_OK;
}

esp_err_t widget_indoor_climate_update_data(void)
{
    widget_t *widget = NULL;
    if (get_widget_by_type(WIDGET_TYPE_INDOOR_CLIMATE, &widget) != ESP_OK)
        return ESP_FAIL;
    if (widget->lv_obj == NULL || widget->child == NULL)
        return ESP_FAIL;

    return ic_refresh(widget, (indoor_climate_t *)widget->child);
}
