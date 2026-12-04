#include "ota_context.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "ota_ctx";

/* A session that has not received a byte for this long, and that another client replaces by a start
 * with a different session id, is abandoned (the board has no route to cancel an update). A session
 * that is still receiving data is never taken over. */
#define OTA_STALE_SESSION_MS 30000
static ota_context_t s_ctx;

/* For the screen of the update (see ota_context.h) */
static uint32_t s_session_seq;
static uint32_t s_failure_seq;
static bool     s_committed;            /* the last session ended with the boot partition set */
static volatile bool s_restart_screen_done;

void ota_context_init(void)
{
    memset(&s_ctx, 0, sizeof(s_ctx));
    s_ctx.lock = xSemaphoreCreateMutex();
    s_ctx.in_progress = false;
    s_ctx.offset = 0;
    s_ctx.total_size = 0;
}

static void _lock(void)   { xSemaphoreTake(s_ctx.lock, portMAX_DELAY); }
static void _unlock(void) { xSemaphoreGive(s_ctx.lock); }

esp_err_t ota_context_start(size_t total_size, const char *session_id)
{
    _lock();

    if (s_ctx.in_progress)
    {
        const char *new_id = session_id ? session_id : "";
        int64_t idle_ms = (esp_timer_get_time() - s_ctx.last_activity_us) / 1000;

        if (strcmp(s_ctx.session_id, new_id) != 0 && idle_ms >= OTA_STALE_SESSION_MS)
        {
            /* esp_ota_abort() frees the handle of the interrupted session */
            ESP_LOGW(TAG, "stale session aborted: no data for %lld ms, %u bytes had been written, a new session starts",
                     (long long)idle_ms, (unsigned)s_ctx.offset);
            esp_ota_abort(s_ctx.handle);
            s_ctx.in_progress = false;
            s_ctx.offset = 0;
            s_ctx.total_size = 0;
            s_ctx.session_id[0] = '\0';
            s_failure_seq++;
        }
        else
        {
            _unlock();
            ESP_LOGW(TAG, "OTA already in progress");
            return ESP_ERR_INVALID_STATE;
        }
    }

    const esp_partition_t *update_partition = esp_ota_get_next_update_partition(NULL);
    if (update_partition == NULL)
    {
        _unlock();
        ESP_LOGE(TAG, "No OTA partition found");
        return ESP_FAIL;
    }

    esp_err_t err = esp_ota_begin(update_partition, OTA_SIZE_UNKNOWN, &s_ctx.handle);
    if (err != ESP_OK)
    {
        _unlock();
        ESP_LOGE(TAG, "esp_ota_begin failed: %s", esp_err_to_name(err));
        return err;
    }

    s_ctx.update_partition = update_partition;
    s_ctx.offset = 0;
    s_ctx.total_size = total_size;
    s_ctx.in_progress = true;
    s_ctx.last_activity_us = esp_timer_get_time();
    s_session_seq++;
    s_committed = false;
    s_restart_screen_done = false;
    if (session_id)
    {
        strncpy(s_ctx.session_id, session_id, sizeof(s_ctx.session_id)-1);
        s_ctx.session_id[sizeof(s_ctx.session_id)-1] = '\0';
    }
    else
    {
        s_ctx.session_id[0] = '\0';
    }

    ESP_LOGI(TAG, "OTA started on partition %s (size=%u)",
             update_partition->label, (unsigned)total_size);

    _unlock();
    return ESP_OK;
}


esp_err_t ota_context_write(size_t offset, const uint8_t *data, size_t len, size_t *written)
{
    if (written)
        *written = 0;

    _lock();
    if (!s_ctx.in_progress)
    {
        _unlock();
        return ESP_ERR_INVALID_STATE;
    }
    if (offset != s_ctx.offset)
    {
        // offset mismatch: caller should resend from correct offset
        _unlock();
        return ESP_ERR_INVALID_SIZE;
    }

    esp_err_t err = esp_ota_write(s_ctx.handle, (const void*)data, len);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ota_write failed: %s", esp_err_to_name(err));
        _unlock();
        return err;
    }

    s_ctx.offset += len;
    s_ctx.last_activity_us = esp_timer_get_time();
    if (written)
        *written = len;

    _unlock();
    return ESP_OK;
}

esp_err_t ota_context_commit(void)
{
    _lock();
    if (!s_ctx.in_progress)
    {
        _unlock();
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = esp_ota_end(s_ctx.handle);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ota_end failed: %s", esp_err_to_name(err));
        /* esp_ota_end() releases the handle whether or not the image is valid (IDF 6.0.1,
         * esp_ota_ops.c): the session is over. Leaving it "in progress" would make every later
         * start answer ESP_ERR_INVALID_STATE until the next restart. */
        s_ctx.in_progress = false;
        s_ctx.offset = 0;
        s_ctx.total_size = 0;
        s_ctx.session_id[0] = '\0';
        s_failure_seq++;
        _unlock();
        return err;
    }

    // set boot partition to the newly written one
    err = esp_ota_set_boot_partition(s_ctx.update_partition);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %s", esp_err_to_name(err));
        /* the handle was released by esp_ota_end() above: the session is over as well */
        s_ctx.in_progress = false;
        s_ctx.offset = 0;
        s_ctx.total_size = 0;
        s_ctx.session_id[0] = '\0';
        s_failure_seq++;
        _unlock();
        return err;
    }

    // keep the context info for status until reboot or explicit abort
    s_ctx.in_progress = false;
    s_committed = true;
    _unlock();
    ESP_LOGI(TAG, "OTA commit success, new partition set: %s", s_ctx.update_partition->label);
    return ESP_OK;
}


esp_err_t ota_context_abort(void)
{
    _lock();
    if (!s_ctx.in_progress)
    {
        _unlock();
        return ESP_ERR_INVALID_STATE;
    }
    esp_ota_abort(s_ctx.handle);   // frees the handle of the session
    s_failure_seq++;
    s_ctx.in_progress = false;
    s_ctx.offset = 0;
    s_ctx.total_size = 0;
    s_ctx.session_id[0] = '\0';
    _unlock();
    ESP_LOGI(TAG, "OTA aborted");
    return ESP_OK;
}


void ota_context_get_status(size_t *offset, size_t *total_size, bool *in_progress)
{
    _lock();

    if (offset)
        *offset = s_ctx.offset;

    if (total_size)
        *total_size = s_ctx.total_size;

    if (in_progress)
        *in_progress = s_ctx.in_progress;

    _unlock();
}


const esp_partition_t* ota_context_get_update_partition(void)
{
    const esp_partition_t *p;
    _lock();
    p = s_ctx.update_partition;
    _unlock();
    return p;
}



void ota_context_get_progress(ota_progress_t *progress)
{
    _lock();
    progress->offset = s_ctx.offset;
    progress->total = s_ctx.total_size;
    progress->session_seq = s_session_seq;
    progress->failure_seq = s_failure_seq;
    progress->idle_ms = 0;
    if (s_ctx.in_progress)
    {
        progress->phase = OTA_PHASE_WRITING;
        progress->idle_ms = (uint32_t)((esp_timer_get_time() - s_ctx.last_activity_us) / 1000);
    }
    else
    {
        progress->phase = s_committed ? OTA_PHASE_COMMITTED : OTA_PHASE_IDLE;
    }
    _unlock();
}

void ota_context_restart_screen_done(void)
{
    s_restart_screen_done = true;
}

/* Waits (bounded) until the restart screen is on the display, when an image was committed. Nothing to wait for
 * otherwise. */
void ota_context_wait_restart_screen(uint32_t timeout_ms)
{
    if (!s_committed)
        return;

    for (uint32_t waited = 0; !s_restart_screen_done && waited < timeout_ms; waited += 50)
        vTaskDelay(pdMS_TO_TICKS(50));
}
