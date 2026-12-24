#include "clock_source.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <inttypes.h>
#include <stdio.h>
#include <math.h>

static const char *TAG = "CLOCK";

/* RTC memory that no start initialises: it survives a software restart, a panic and a light sleep, and holds garbage after
 * a power cut (clock_state_valid() tells). The clock of the chip is lost with the power as well, so a lost state and a
 * lost clock go together; the other way round (a valid clock and no state) is a clock set by firmware that did not know
 * about sources, which clock_view() calls SNTP. */
static RTC_NOINIT_ATTR clock_state_t s_state;

static StaticSemaphore_t s_lock_buf;
static SemaphoreHandle_t s_lock;
static clock_changed_cb_t s_changed_cb;

static void lock(void)
{
    if (s_lock != NULL)
        xSemaphoreTake(s_lock, portMAX_DELAY);
}

static void unlock(void)
{
    if (s_lock != NULL)
        xSemaphoreGive(s_lock);
}

void clock_source_init(void)
{
    if (s_lock == NULL)
        s_lock = xSemaphoreCreateMutexStatic(&s_lock_buf);
}

/* The caller holds the lock. */
static void read_info(clock_info_t *out)
{
    struct timeval tv;
    bool ok = gettimeofday(&tv, NULL) == 0 && (int64_t)tv.tv_sec >= CLOCK_VALID_MIN_S;
    int64_t now = ok ? (int64_t)tv.tv_sec : 0;

    clock_view_t v = clock_view(ok, &s_state, now);
    out->source = v.source;
    out->has_age = v.has_age;
    out->age_s = v.age_s;
    out->epoch_s = ok ? now : 0;
    out->epoch_ms = ok ? (int32_t)(tv.tv_usec / 1000) : 0;
}

void clock_source_note_sntp(struct timeval *tv)
{
    if (tv == NULL)
        return;
    lock();
    clock_state_seal(&s_state, CLOCK_SOURCE_SNTP, (int64_t)tv->tv_sec);
    unlock();
    ESP_LOGI(TAG, "set by SNTP: epoch=%" PRId64, (int64_t)tv->tv_sec);
}

void clock_source_get(clock_info_t *out)
{
    lock();
    read_info(out);
    unlock();
}

esp_err_t clock_source_set_from_app(double epoch, clock_set_decision_t *decision, clock_info_t *after)
{
    esp_err_t err = ESP_OK;
    bool applied = false;
    clock_set_decision_t d;

    lock();
    clock_info_t before;
    read_info(&before);
    clock_view_t view = { before.source, before.has_age, before.age_s };
    d = clock_decide_app_set(&view, epoch);
    if (d == CLOCK_SET_APPLY)
    {
        double whole = floor(epoch);
        struct timeval tv = { .tv_sec = (time_t)whole, .tv_usec = (suseconds_t)((epoch - whole) * 1e6) };
        if (tv.tv_usec > 999999)
            tv.tv_usec = 999999;
        if (settimeofday(&tv, NULL) != 0)
        {
            err = ESP_FAIL;
        }
        else
        {
            clock_state_seal(&s_state, CLOCK_SOURCE_APP, (int64_t)tv.tv_sec);
            applied = true;
        }
    }
    if (after != NULL)
        read_info(after);
    unlock();

    if (decision != NULL)
        *decision = d;
    if (applied)
    {
        ESP_LOGI(TAG, "set by the app: epoch=%.3f (was %s)", epoch, clock_source_name(before.source));
        if (s_changed_cb != NULL)
            s_changed_cb();
    }
    else if (d == CLOCK_SET_IGNORED_SNTP_RECENT)
    {
        ESP_LOGI(TAG, "time from the app ignored: SNTP set the clock %" PRId64 " s ago", before.age_s);
    }
    return err;
}

void clock_source_set_changed_cb(clock_changed_cb_t cb)
{
    s_changed_cb = cb;
}

void clock_source_log(const char *why)
{
    clock_info_t info;
    clock_source_get(&info);

    char epoch[24];
    char age[24];
    if (info.source == CLOCK_SOURCE_NONE)
        snprintf(epoch, sizeof(epoch), "-");
    else
        snprintf(epoch, sizeof(epoch), "%" PRId64 ".%03" PRId32, info.epoch_s, info.epoch_ms);
    if (info.has_age)
        snprintf(age, sizeof(age), "%" PRId64, info.age_s);
    else
        snprintf(age, sizeof(age), "-");

    ESP_LOGI(TAG, "epoch=%s source=%s age_s=%s (%s)", epoch, clock_source_name(info.source), age, why);
}
