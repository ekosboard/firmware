#include "widget/indoor_climate.h"
#include "climate_model.h"
#include "time_format.h"
#include "air_quality.h"
#include "data_provider.h"
#include "provider_manager.h"
#include "widget.h"
#include "widget_config_list.h"
#include "widget_frame.h"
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
 * classes (S 200x160, M 400x240, L 400x320), the largest one whose reference size fits in the box; the top
 * part is anchored to the top-left corner of the widget (the right-hand items to the right edge), the air band
 * to the bottom of the box, nothing is scaled. The air band is in all three classes, and in none when the
 * sensor has no gas channel. One setting, `units` (metric: degrees C and hPa; imperial: degrees F and inHg), read at
 * every update; an instance without it, or with a value this firmware does not know, stays metric.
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

/* The time in the corner is the time of the screen, the one the clock next to it shows: both take it from
 * widget_schedule_display_time() (widget_align.h), read once for the widgets updated together. */

#define RIGHT_INSET             16      /* the time of the measurement */
#define RIGHT_INSET_NODATA      14      /* "No data" in its place (design: x 323, width 63) */
#define TITLE_X                 47      /* "INDOOR" */
#define TIME_GAP                12      /* the least room between the title and the time of the corner */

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

/* Hatching of the calibrating state: bars of 2 px every 4 px, as an 8x8 1-bit image tiled over the segment.
 * Palette: index 0 transparent, index 1 black; each row 0xCC = black, black, clear, clear, black, black, clear, clear. */
static const uint8_t HATCH_MAP[] = {
    0x00, 0x00, 0x00, 0x00,     /* palette 0: transparent (B, G, R, A) */
    0x00, 0x00, 0x00, 0xFF,     /* palette 1: opaque black */
    0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC,
};
#define HATCH_TILE      8

static const lv_image_dsc_t HATCH_IMAGE = {
    .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_I1, .flags = 0, .w = HATCH_TILE, .h = HATCH_TILE,
                .stride = 1 },
    .data_size = sizeof(HATCH_MAP),
    .data = HATCH_MAP,
};

#define SEG_BORDER      2       /* frame of an empty segment */
#define HATCH_MARGIN    2       /* clear px between the frame and the first bar, and before the frame at the end */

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
    widget_frame_apply(widget->lv_obj, widget->width, widget->height);   /* bottom and right frame, inside the box */
    lv_obj_set_style_text_color(widget->lv_obj, lv_color_black(), LV_PART_MAIN | LV_STATE_DEFAULT);

    c->icon = ic_new_label(widget->lv_obj);
    lv_obj_set_style_text_font(c->icon, &symbol_nerdfont_22, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_label_set_text(c->icon, ICON_HOME_HOME_THERMOMETER);
    lv_obj_align(c->icon, LV_ALIGN_TOP_LEFT, 16, 15);

    c->title = ic_new_label(widget->lv_obj);
    lv_label_set_text(c->title, "INDOOR");
    ic_place(c->title, &roboto_bold_18, false, TITLE_X, 15);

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
        lv_obj_set_style_border_width(c->air_seg[i], SEG_BORDER, LV_PART_MAIN | LV_STATE_DEFAULT);

        /* hatching: a child inside the frame, transparent, with the tiled image as background */
        c->air_hatch[i] = lv_obj_create(c->air_seg[i]);
        lv_obj_remove_style_all(c->air_hatch[i]);
        lv_obj_remove_flag(c->air_hatch[i], LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_opa(c->air_hatch[i], LV_OPA_TRANSP, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_image_src(c->air_hatch[i], &HATCH_IMAGE, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_image_tiled(c->air_hatch[i], true, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_add_flag(c->air_hatch[i], LV_OBJ_FLAG_HIDDEN);
    }

    ic_set_text(c->hum_label, "Humidity");
    ic_set_text(c->press_label, "Pressure");
    ic_set_text(c->air_label, "Air quality");
}

/* One segment of the air band: full (a level reached), frame (empty), or frame + hatching (calibrating). */
static void ic_style_segment(indoor_climate_t *c, int i, const climate_rect_t *r, bool filled, bool hatched)
{
    lv_obj_set_pos(c->air_seg[i], r->x, r->y);
    lv_obj_set_size(c->air_seg[i], r->w, r->h);
    lv_obj_set_style_bg_opa(c->air_seg[i], filled ? LV_OPA_COVER : LV_OPA_TRANSP, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(c->air_seg[i], filled ? 0 : SEG_BORDER, LV_PART_MAIN | LV_STATE_DEFAULT);

    ic_set_hidden(c->air_hatch[i], !hatched);
    if (hatched)
    {
        /* inside the frame: HATCH_MARGIN clear px, then a 2 px bar every 4 px, the last bar ending at least
         * HATCH_MARGIN px before the frame; the bars fill the inside from top to bottom */
        int32_t inner_w = r->w - 2 * SEG_BORDER;
        int32_t avail = inner_w - 2 * HATCH_MARGIN;
        int32_t bars = (avail + 2) / 4;
        if (bars < 1)
            bars = 1;
        lv_obj_set_pos(c->air_hatch[i], HATCH_MARGIN, 0);
        lv_obj_set_size(c->air_hatch[i], 4 * (bars - 1) + 2, r->h - 2 * SEG_BORDER);
    }
}

/* The air band, anchored to the bottom of the box (positions: climate_model_air_layout). */
static void ic_apply_air_band(indoor_climate_t *c, climate_class_t cls, const climate_view_t *v, int32_t width, int32_t height)
{
    bool band = (v->air_state != CLIMATE_AIR_NONE);
    climate_air_layout_t l;
    climate_model_air_layout(cls, width, height, &l);

    ic_set_hidden(c->air_rule, !band || !l.has_rule);
    ic_set_hidden(c->air_label, !band || !l.has_label);
    ic_set_hidden(c->air_word, !band);
    for (int i = 0; i < 4; i++)
        ic_set_hidden(c->air_seg[i], !band);
    if (!band)
        return;

    if (l.has_rule)
    {
        lv_obj_set_size(c->air_rule, l.rule.w, l.rule.h);
        lv_obj_set_pos(c->air_rule, l.rule.x, l.rule.y);
    }
    if (l.has_label)
        ic_place(c->air_label, &roboto_reg_18, false, l.label_x, l.label_y);

    ic_set_text(c->air_word, v->air_word);
    if (cls == CLIMATE_CLASS_S)
        ic_place(c->air_word, &roboto_bold_18, l.word_right, l.word_inset, l.word_y);
    else
        ic_place(c->air_word, &roboto_bold_22, l.word_right, l.word_inset, l.word_y);

    for (int i = 0; i < 4; i++)
    {
        bool filled = (v->air_state == CLIMATE_AIR_LEVEL && i < v->air_filled);
        ic_style_segment(c, i, &l.seg[i], filled, v->air_state == CLIMATE_AIR_CALIBRATING);
    }
}

/* Class, positions, fonts, strings. Under the LVGL lock. */
static void ic_apply(widget_t *widget, indoor_climate_t *c, const climate_view_t *v)
{
    climate_class_t cls = climate_model_class(widget->width, widget->height);
    bool big = (cls != CLIMATE_CLASS_S);
    climate_top_layout_t top = climate_model_top_layout(cls);

    lv_obj_set_size(c->rule, widget->width - 32, 2);                    /* 16 px from the left and right edges */
    lv_obj_align(c->rule, LV_ALIGN_TOP_LEFT, 16, 44);

    /* corner: the time of the measurement, "No data" instead when there is no reading (class S: below) */
    /* the full time ("2:05 PM") when it fits between the title and the right edge, else the compact one ("2:05p"); the 24 h
     * text is the same in both, so nothing moves for a board that never changed the format */
    const char *time = v->time;
    if (v->valid && strcmp(v->time, v->time_compact) != 0)
    {
        const int32_t room = widget->width - RIGHT_INSET - TITLE_X - TIME_GAP -
                             (int32_t)lv_text_get_width("INDOOR", 6, &roboto_bold_18, 0);
        if ((int32_t)lv_text_get_width(v->time, (uint32_t)strlen(v->time), &roboto_reg_18, 0) > room)
            time = v->time_compact;
    }
    ic_set_text(c->updated, time);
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

    ic_apply_air_band(c, cls, v, widget->width, widget->height);

    if (!big)
    {
        /* S: one big value, one line under it */
        ic_place(c->temp, &roboto_bold_64, false, 13, top.temp_y);
        if (v->valid)
        {
            ic_place_unit(c->temp_unit, v->temperature_unit, &roboto_reg_28, &roboto_bold_64, v->temperature, 13, 6, top.temp_unit_y);

            char text[24];
            snprintf(text, sizeof(text), "%s %%", v->humidity);
            ic_set_text(c->hum, text);
            ic_place(c->hum, &roboto_reg_18, false, 15, top.row_y);
            snprintf(text, sizeof(text), "%s %s", v->pressure, v->pressure_unit);
            ic_set_text(c->press, text);
            ic_place(c->press, &roboto_reg_18, true, 14, top.row_y);
        }
        else
        {
            ic_set_text(c->nodata, CLIMATE_NODATA);
            ic_place(c->nodata, &roboto_reg_18, false, 15, top.row_y);
        }
        return;
    }

    /* M and L: three measures */
    ic_place(c->temp, &roboto_bold_96, false, 12, top.temp_y);
    if (v->valid)
        ic_place_unit(c->temp_unit, v->temperature_unit, &roboto_reg_48, &roboto_bold_96, v->temperature, 12, 8, top.temp_unit_y);

    ic_place(c->hum_label, &roboto_reg_18, false, 15, top.row_label_y);
    ic_place(c->press_label, &roboto_reg_18, false, 207, top.row_label_y);

    ic_set_text(c->hum, v->humidity);
    ic_place(c->hum, &roboto_bold_48, false, 14, top.row_y);
    ic_set_text(c->press, v->pressure);
    ic_place(c->press, &roboto_bold_48, false, 206, top.row_y);
    if (v->valid)
    {
        ic_place_unit(c->hum_unit, "%", &roboto_reg_28, &roboto_bold_48, v->humidity, 14, 6, top.hum_unit_y);
        ic_place_unit(c->press_unit, v->pressure_unit, &roboto_reg_22, &roboto_bold_48, v->pressure, 206, 6, top.press_unit_y);
    }
}

/* ───────────────────────── DATA ───────────────────────── */

/* The sensor: the first provider of SOURCES that gives a reading. CLIMATE_NO_SENSOR when none is there (not
 * compiled in, or no chip answered at boot); CLIMATE_SENSOR_ERROR when one is there but did not give a
 * reading. *has_gas tells whether the chosen sensor has a gas channel; *gas is 0 when the gas value is not
 * valid. */
static climate_state_t ic_read_sensor(float *t, float *h, float *p, float *gas, float *gas_profile, bool *has_gas, const char **source)
{
    climate_state_t result = CLIMATE_NO_SENSOR;
    *has_gas = false;
    *gas = 0.0f;
    *gas_profile = 0.0f;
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
        if (SOURCE_HAS_GAS[i] && provider_data_get_float(data, "gas_profile", gas_profile) != ESP_OK)
            *gas_profile = 0.0f;                        /* a provider that does not name its profile: one scale only */
        return CLIMATE_OK;
    }
    return result;
}

/* ── relative air level: state kept in RAM (it survives light sleep) and its baseline in NVS (it survives a
 *    reset), see air_quality.h ── */

#define AIR_NVS_NAMESPACE       "air_rel"
#define AIR_NVS_KEY             "state"
#define AIR_NVS_VERSION         2

typedef struct {
    uint32_t    version;
    float       baseline_ohm;
    uint32_t    span_s;
    float       profile;        /* heater profile of the provider when the baseline was kept (0: none named) */
} air_blob_t;

static air_state_t  s_air;
static bool         s_air_started;
static float        s_air_saved_baseline;
static uint32_t     s_air_saved_span;
static int64_t      s_air_last_us;
static float        s_air_profile;      /* heater profile behind the baseline */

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
    s_air_profile = blob.profile;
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

    air_blob_t blob = { .version = AIR_NVS_VERSION, .baseline_ohm = s_air.baseline_ohm, .span_s = s_air.baseline_span_s,
                        .profile = s_air_profile };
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

static air_level_t air_feed(float gas_ohm, float profile)
{
    if (!s_air_started)
        air_load();
    if (!(gas_ohm > 0.0f))
        return AIR_NOT_READY;

    /* The scale of the gas resistance depends on the heater profile (150 ms reads 6 kohm, 2 s reads 40 kohm): a
     * baseline kept with another profile says nothing about this one. Start again: the level shows "not ready"
     * (never a wrong value) until the baseline has been observed long enough. */
    if (profile != s_air_profile)
    {
        ESP_LOGW(TAG, "air (relative): heater profile %.0f, the baseline was kept with %.0f: starting again", profile, s_air_profile);
        air_relative_init(&s_air, 0.0f, 0);
        s_air_profile = profile;
        s_air_saved_baseline = 0.0f;
        s_air_saved_span = 0;
    }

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

/* The `units` setting of the instance. A missing key or an unknown value is metric; an unknown, non-empty value is
 * said in the log (the form of the app offers the two values only). */
static climate_units_t ic_read_units(const widget_t *widget)
{
    climate_units_t units;
    const char *text = widget_config_list_get_value(widget->config, "units");
    if (!climate_model_parse_units(text, &units) && text != NULL && text[0] != '\0')
        ESP_LOGW(TAG, "setting units '%.10s' is not metric or imperial: metric used", text);
    return units;
}

/* Reads the sensor and the system time, then shows them. Under the LVGL lock, widget drawn. */
static esp_err_t ic_refresh(widget_t *widget, indoor_climate_t *c)
{
    float t = 0.0f, h = 0.0f, p = 0.0f, gas = 0.0f, gas_profile = 0.0f;
    bool has_gas = false;
    const char *source = NULL;
    climate_state_t state = ic_read_sensor(&t, &h, &p, &gas, &gas_profile, &has_gas, &source);

    air_level_t air = (state == CLIMATE_OK && has_gas) ? air_feed(gas, gas_profile) : AIR_NOT_READY;

    bool time_valid = widget_schedule_time_is_synced();
    time_t shown = widget_schedule_display_time();          /* same rule and same reading as the clock's */
    struct tm local;
    localtime_r(&shown, &local);

    climate_view_t view;
    climate_model_build(&view, state, t, h, p, ic_read_units(widget), time_valid, &local, time_format_current(), air, has_gas);

    ic_apply(widget, c, &view);

    if (!view.valid)
        ESP_LOGW(TAG, "%s: showing \"no data\"", view.status);
    else
        ESP_LOGI(TAG, "showing %s %s, %s %%, %s %s from \"%s\"", view.temperature, view.temperature_unit, view.humidity,
                view.pressure, view.pressure_unit, source);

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
    widget_frame_apply(widget->lv_obj, widget->width, widget->height);   /* the size may have crossed the limit */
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
